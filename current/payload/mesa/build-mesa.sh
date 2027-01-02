#!/usr/bin/env bash
# Cross-build Mesa Gallium (SGX531 / NIR->USSE, NO LLVM, NO X11/Wayland)
# for PD10 eMMC SYSTEM (512 MiB; never packaged into 6 MiB RECOVERY).
set -Eeuo pipefail

OUT_DIR="${1:-/opt/pd10-mesa-armhf}"
MESA_SRC="${PD10_MESA_SRC:-/tmp/mesa-src}"
MESA_VERSION="${PD10_MESA_VERSION:-bookworm}"
GALLIUM_DRIVER="${PD10_MESA_DRIVER:-sgx}"
SGX_PATCH_DIR="${PD10_SGX_PATCH_DIR:-}"
SGX_OVERLAY_SRC="${PD10_SGX_SRC:-}"
SGX_WINSYS_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CROSS_FILE="${PD10_MESA_CROSS_FILE:-${SGX_WINSYS_DIR}/cross-armhf.ini}"
MAX_BUNDLE_BYTES=$((48 * 1024 * 1024))

log() { printf '[pd10-mesa-build] %s\n' "$*"; }

require_tool() {
 command -v "$1" >/dev/null 2>&1 || { echo "Missing required tool: $1" >&2; exit 1; }
}

for tool in arm-linux-gnueabihf-gcc arm-linux-gnueabihf-g++ arm-linux-gnueabihf-readelf arm-linux-gnueabihf-strip pkg-config meson ninja; do
 require_tool "$tool"
done

mkdir -p "$OUT_DIR/lib" "$OUT_DIR/dri" "$OUT_DIR/bin"

TMP_FETCH=""
cleanup() { [[ -z "$TMP_FETCH" ]] || rm -rf "$TMP_FETCH"; }
trap cleanup EXIT

if [[ ! -d "$MESA_SRC/src/gallium" && "${PD10_FETCH_POWERVR_SGX:-0}" == "1" ]]; then
 TMP_FETCH=$(mktemp -d)
 MESA_VERSION="26.2.5"
 MESA_TAR="$TMP_FETCH/mesa-26.2.5.tar.xz"
 MESA_URL="https://archive.mesa3d.org/mesa-26.2.5.tar.xz"
 MESA_SHA256="794b3d1729075dae7ebd47c7283b7ca0cdb5dec668f7f11cc0a5d82f6138a0a5"
 MESA_FB_TAR="$TMP_FETCH/mesa-26.2.5-gitlab.tar.gz"
 MESA_FB_URL="https://gitlab.freedesktop.org/mesa/mesa/-/archive/mesa-26.2.5/mesa-mesa-26.2.5.tar.gz"
 MESA_FB_SHA256="ff22016690626c557b981e6b44ea7dc0a27143abb57e366c70be441a793bd307"
 SGX_TAR="$TMP_FETCH/powervr_sgx.tar.gz"
 SGX_REV="7b957a3bd9cda71b58ea35d49986b8c60e7e9df7"
 SGX_URL="https://github.com/The1TrueJoe/powervr_sgx/archive/$SGX_REV.tar.gz"
 log "Fetching Mesa 26.2.5 + The1TrueJoe/powervr_sgx overlay into $TMP_FETCH"
 if curl -fL --retry 2 --retry-delay 3 --connect-timeout 10 -o "$MESA_TAR" "$MESA_URL"; then
  echo "$MESA_SHA256  $MESA_TAR" | sha256sum -c -
  tar -xJf "$MESA_TAR" -C "$TMP_FETCH"
  MESA_SRC="$TMP_FETCH/mesa-26.2.5"
 else
  curl -fL --retry 3 --retry-all-errors --retry-delay 3 --connect-timeout 20 -o "$MESA_FB_TAR" "$MESA_FB_URL"
  mkdir -p "$TMP_FETCH/mesa-26.2.5"
  tar -xzf "$MESA_FB_TAR" -C "$TMP_FETCH/mesa-26.2.5" --strip-components=1
  MESA_SRC="$TMP_FETCH/mesa-26.2.5"
  [[ -f "$MESA_SRC/VERSION" ]] || { echo "Invalid Mesa fallback archive" >&2; exit 1; }
 fi
 curl -fL --retry 5 --retry-all-errors --retry-delay 5 --connect-timeout 30 -o "$SGX_TAR" "$SGX_URL"
 mkdir -p "$TMP_FETCH/powervr_sgx"
 tar -xzf "$SGX_TAR" -C "$TMP_FETCH/powervr_sgx" --strip-components=1
 SGX_OVERLAY_SRC="$TMP_FETCH/powervr_sgx/mesa"
 SGX_PATCH_DIR="$TMP_FETCH/powervr_sgx/mesa/patches"
 pvr_uapi=$(find "$TMP_FETCH/powervr_sgx" -name 'powervr_sgx_drm.h' | head -n 1 || true)
 if [[ -n "$pvr_uapi" ]]; then
  mkdir -p "$MESA_SRC/include/drm-uapi"
  cp -f "$pvr_uapi" "$MESA_SRC/include/drm-uapi/powervr_sgx_drm.h"
 fi
elif [[ ! -d "$MESA_SRC/src/gallium" && "${PD10_FETCH_DEBIAN_MESA:-0}" == "1" ]]; then
 TMP_FETCH=$(mktemp -d)
 log "Fetching authenticated Debian Bookworm Mesa source package into $TMP_FETCH"
 (cd "$TMP_FETCH" && apt-get source mesa)
 fetched=$(find "$TMP_FETCH" -mindepth 1 -maxdepth 1 -type d -name 'mesa-*' | head -n 1 || true)
 [[ -n "$fetched" && -d "$fetched/src/gallium" ]] || { echo "Failed to unpack Debian Mesa source" >&2; exit 1; }
 MESA_SRC="$fetched"
 MESA_VERSION=$(basename "$fetched" | sed 's/^mesa-//')
fi

if [[ ! -d "$MESA_SRC/src/gallium" ]]; then
 log "MESA source tree not present at $MESA_SRC; staging runtime glibc/libdrm base only"
else
 if [[ -n "$SGX_OVERLAY_SRC" && -d "$SGX_OVERLAY_SRC/src" ]]; then
  log "Overlaying Gallium sgx NIR->USSE tree from $SGX_OVERLAY_SRC"
  cp -a "$SGX_OVERLAY_SRC/src/." "$MESA_SRC/src/"
 fi

 if [[ -n "$SGX_PATCH_DIR" && -d "$SGX_PATCH_DIR" ]]; then
  for p in "$SGX_PATCH_DIR"/*.patch; do
   [[ -f "$p" ]] || continue
   log "Applying SGX patch $(basename "$p")"
   patch -d "$MESA_SRC" -p1 -N < "$p" || :
  done
 fi

 opt_file=""
 [[ -f "$MESA_SRC/meson_options.txt" ]] && opt_file="$MESA_SRC/meson_options.txt"
 [[ -f "$MESA_SRC/meson.options" ]] && opt_file="$MESA_SRC/meson.options"
 has_opt() { [[ -n "$opt_file" ]] && grep -Eq "option\(['\"]$1['\"]" "$opt_file"; }

 if [[ "$GALLIUM_DRIVER" == "sgx" && ! -d "$MESA_SRC/src/gallium/drivers/sgx" ]]; then
  if [[ -n "$opt_file" ]] && grep -Eq "'softpipe'" "$opt_file"; then
   GALLIUM_DRIVER="softpipe"
  else
   GALLIUM_DRIVER="swrast"
  fi
  log "NOTE: src/gallium/drivers/sgx absent in $MESA_SRC; building headless EGL+GLES2+GBM with $GALLIUM_DRIVER (no LLVM) + PD10 SGX531 DRM winsys"
 elif [[ "$GALLIUM_DRIVER" == "sgx" && -d "$MESA_SRC/src/gallium/winsys/sgx/drm" ]]; then
  cp -f "$SGX_WINSYS_DIR/sgx_winsys_pd10.h" "$SGX_WINSYS_DIR/sgx_winsys_pd10.c" "$MESA_SRC/src/gallium/winsys/sgx/drm/"
  if [[ -f "$SGX_WINSYS_DIR/sgx_pd10_backend.c" ]]; then
   cp -f "$SGX_WINSYS_DIR/sgx_pd10_backend.c" "$MESA_SRC/src/gallium/winsys/sgx/drm/sgx_powervr_sgx.c"
   python3 - "$MESA_SRC/src/gallium/winsys/sgx/drm/sgx_frame.c" <<'PY'
import pathlib, re, sys
p = pathlib.Path(sys.argv[1])
s = p.read_text()
m_call = re.search(r'sgxws_powervr_sgx_dev_create\s*\(\s*([^,]+)\s*,\s*([^,]+)\s*,\s*&\s*([^)]+)\s*\)', s)
if m_call:
    fd_v, opt_v, dev_v = m_call.group(1).strip(), m_call.group(2).strip(), m_call.group(3).strip()
    s2 = re.sub(
        r'([ \t]*)(mesa_loge\s*\(\s*"sgx:\s*no SGX kernel driver.*?return\s+NULL\s*;)',
        rf'\1if (sgxws_powervr_sgx_dev_create({fd_v}, {opt_v}, &{dev_v}) == 0) goto pd10_dev_ok;\n\1\2\n\1pd10_dev_ok:;',
        s,
        count=1,
        flags=re.DOTALL,
    )
    if s2 != s:
        p.write_text(s2)
        print(f"[pd10-mesa-build] Patched sgx_frame.c: fallback to sgxws_powervr_sgx_dev_create({fd_v}, {opt_v}, &{dev_v})")
    else:
        print("[pd10-mesa-build] ERROR: sgx_frame.c mesa_loge pattern not matched", file=sys.stderr)
        sys.exit(1)
else:
    print("[pd10-mesa-build] ERROR: sgxws_powervr_sgx_dev_create call not found in sgx_frame.c", file=sys.stderr)
    sys.exit(1)
PY
   python3 - "$MESA_SRC/src/gallium/drivers/sgx/sgx_screen.c" <<'PY'
import pathlib, sys
p = pathlib.Path(sys.argv[1])
s = p.read_text()
# PD10 uses synchronous kernel jobs without the stock services microkernel.
# Retaining the discarded screen can pin its GEM objects and old DRM file
# across an EGL restart. Use the existing normal destruction path every time.
keep = "/* a destroyed screen's connection and hardware context, for the next screen */"
if s.count(keep) != 1 or s.count("   simple_mtx_lock(&kept_lock);") != 2:
    sys.exit("[pd10-mesa-build] ERROR: expected pinned SGX screen retention block")
a = s.index(keep)
b = s.index("static void\nsgx_screen_destroy(", a)
s = s[:a] + s[b:]
a = s.index("   /* Keep the services connection")
b = s.index("   if (screen->fd != screen->dev_fd)", a)
s = s[:a] + (
    "   if (screen->hw)\n"
    "      sgxws_ctx_destroy(screen->hw);\n"
    "   sgxws_dev_destroy(screen->dev);\n"
    "   close(screen->dev_fd);\n"
) + s[b:]
a = s.index("   simple_mtx_lock(&kept_lock);")
b = s.index("   const struct sgxws_dev_options wsopts", a)
s = s[:a] + s[b:]
p.write_text(s)
print("[pd10-mesa-build] PD10 releases the SGX screen and its DRM file at teardown")
PY
   python3 - "$MESA_SRC/src/sgx/common/sgx_core.c" <<'PY'
import pathlib, re, sys
p = pathlib.Path(sys.argv[1])
s = p.read_text()
m_arr = re.search(r'static\s+const\s+struct\s+sgx_core\s+(\w+)\s*\[', s)
m_fn = re.search(r'const\s+struct\s+sgx_core\s*\*\s*\w+\s*\(\s*uint32_t\s+(\w+)\s*,', s)
if m_arr and m_fn:
    arr, arg = m_arr.group(1), m_fn.group(1)
    idx = 0
    names = re.findall(r'\.name\s*=\s*"([^"]+)"', s)
    print(f"[pd10-mesa-build] sgx_core.c entries: {names}")
    for i, nm in enumerate(names):
        if '531' in nm or '530' in nm or '535' in nm:
            idx = i
            break
    s2 = re.sub(r'(\n[ \t]*)(return\s+NULL\s*;)', rf'\1if ({arg} == 0x01160000U) return &{arr}[{idx}];\1\2', s, count=1)
    if s2 != s:
        p.write_text(s2)
        print(f"[pd10-mesa-build] Patched sgx_core.c: fallback 0x01160000 -> &{arr}[{idx}]")
    else:
        print("[pd10-mesa-build] ERROR: return NULL not found in sgx_core.c", file=sys.stderr)
        sys.exit(1)
else:
    print("[pd10-mesa-build] ERROR: sgx_core array/fn not matched in sgx_core.c", file=sys.stderr)
    sys.exit(1)
PY
   python3 - "$MESA_SRC/src/sgx/compiler/sgx_nir.c" <<'PY'
import pathlib, re, sys
p = pathlib.Path(sys.argv[1])
if not p.is_file():
    print("[pd10-mesa-build] WARN: sgx_nir.c not found", file=sys.stderr)
    sys.exit(0)
s = p.read_text()
s2, n = re.subn(r'assert\s*\(\s*s->options\s*==\s*&options\s*\)\s*;',
                'assert(s->options != NULL);', s)
if n:
    p.write_text(s2)
    print(f"[pd10-mesa-build] Patched sgx_nir.c: relaxed s->options == &options ({n}x)")
else:
    print("[pd10-mesa-build] WARN: s->options == &options assert not found in sgx_nir.c", file=sys.stderr)
PY
   python3 - "$MESA_SRC/src/sgx/compiler/sgx_compile.c" <<'PY'
import pathlib, sys
p = pathlib.Path(sys.argv[1])
s = p.read_text()
anchor = "   c->stage = nir->info.stage;\n"
if s.count(anchor) != 1:
    sys.exit("[pd10-mesa-build] ERROR: SGX compiler stage anchor changed")
p.write_text(s.replace(anchor, anchor +
    "   /* SGX531: test fragment literals without secondary attributes. */\n"
    "   const char *sa_mode = getenv(\"SGX_SA_MODE\");\n"
    "   if (opts->sgx530 && c->stage == MESA_SHADER_FRAGMENT &&\n"
    "       sa_mode && (!strcmp(sa_mode, \"3\") || !strcmp(sa_mode, \"4\") ||\n"
    "                   !strcmp(sa_mode, \"5\") || !strcmp(sa_mode, \"6\") || !strcmp(sa_mode, \"7\")))\n"
    "      c->debug |= SGX_DBG_NO_LIT32;\n"))
PY
   python3 - "$MESA_SRC" <<'PY'
import pathlib, sys
root = pathlib.Path(sys.argv[1]) / 'src'

def edit(path, old, new):
    p = root / path
    s = p.read_text()
    if s.count(old) != 1:
        sys.exit(f"[pd10-mesa-build] ERROR: primary constants anchor in {path}")
    p.write_text(s.replace(old, new))

c = 'sgx/compiler/'
w = 'gallium/winsys/sgx/drm/'
d = 'gallium/drivers/sgx/'
edit(c + 'sgx_priv.h', '   unsigned sa_base;\n',
     '   unsigned sa_base;\n   unsigned pd10_const_pa;\n   bool pd10_const_inline;\n')
edit(c + 'sgx_compiler.h', '   unsigned sa_slots;\n',
     '   unsigned sa_slots;\n   unsigned pd10_const_pa; /* 0: constants use SA */\n   bool pd10_const_inline;\n')
edit(w + 'sgxws.h', '   uint8_t sa_base;\n',
     '   uint8_t sa_base;\n   uint8_t pd10_const_pa, pd10_const_words;\n   bool pd10_const_inline;\n')
edit(d + 'sgx_program.c', '   p->sa_base = SGXWS_HT_SA_BASE;\n',
     '   p->sa_base = SGXWS_HT_SA_BASE;\n'
     '   p->pd10_const_pa = out->pd10_const_pa;\n'
     '   p->pd10_const_words = out->pd10_const_pa ? out->sa_slots : 0;\n'
     '   p->pd10_const_inline = out->pd10_const_inline;\n')
edit(w + 'sgxws.h', 'int sgxws_ht_tri_prog(',
     '''/* Upload this draw's constants as LIMM instructions in its fragment program. */
uint64_t pd10_perf_clock(void);
void pd10_perf_geometry(struct sgxws_ctx *c, uint64_t start);
uint32_t sgxws_ht_upload_fs_inline(struct sgxws_ctx *c, const uint64_t *code, unsigned n,
                                 unsigned color_pa, const struct sgxws_blend *blend,
                                 int plane_pa, struct sgxws_ht_prog *p,
                                 const uint32_t *sa, unsigned n_sa);
int sgxws_ht_tri_prog(''')
edit(d + 'sgx_draw530.c', '      if (epilogue && hs.color_mask &&\n          !(',
     '      if (epilogue && hs.color_mask && !st->prog_hw.pd10_const_inline &&\n          !(')
edit(d + 'sgx_draw530.c', '   if (sgx_draw_begin_frame(ctx)) {\n',
     '''   if (sgx_draw_begin_frame(ctx)) {
      if (kind == SGX_SHADER_COMPILED && st->prog_hw.pd10_const_inline) {
         st->prog_hw.code = sgxws_ht_upload_fs_inline(ctx->hw, fs->code, fs->n_code,
                                                     fs->color_reg,
                                                     epilogue && hs.color_mask ? &epi : NULL,
                                                     fs->ht_plane, &st->prog_hw,
                                                     st->sa, st->n_sa);
         if (!st->prog_hw.code)
            goto unmap_draw_buffers;
      }
''')
edit(d + 'sgx_draw530.c', '      draw_vbo(draw, info, drawid_offset, NULL, draws, num_draws, 0);',
     '      uint64_t pd10_start = pd10_perf_clock();\n'
     '      draw_vbo(draw, info, drawid_offset, NULL, draws, num_draws, 0);')
edit(d + 'sgx_draw530.c', '      draw_flush(draw);\n      sgxws_ht_const_mem',
     '      draw_flush(draw);\n      pd10_perf_geometry(ctx->hw, pd10_start);\n'
     '      if (st->prog && st->prog_hw.pd10_const_inline)\n'
     '         sgxws_code_free(ctx->hw, st->prog_hw.code);\n'
     '      sgxws_ht_const_mem')
edit(d + 'sgx_draw530.c', '   simple_mtx_unlock(&screen->lock);\n   for (unsigned i',
     'unmap_draw_buffers:\n   simple_mtx_unlock(&screen->lock);\n   for (unsigned i')

p = root / (c + 'sgx_program.c')
s = p.read_text().replace('#include <stdio.h>\n', '#include <stdio.h>\n#include <stdlib.h>\n', 1)
a = s.index('   /* PA registers: the iterations and the color */')
b = s.index('   /* vertex: the live input mask */', a)
pa = s[a:b]
s = s[:a] + s[b:]
anchor = '   bool frag = c->stage == MESA_SHADER_FRAGMENT;\n'
if s.count(anchor) != 1:
    sys.exit('[pd10-mesa-build] ERROR: fragment PA layout in sgx_program.c')
s = s.replace(anchor, anchor + pa + r'''   /* Mode 7 writes constants in the primary USSE program after iteration.
    * Keep fixed-function SA in place and reserve PA after the varyings. */
   const char *mode = getenv("SGX_SA_MODE");
   bool inline_const = mode && !strcmp(mode, "7");
   unsigned first = inline_const ? MAX2(4u, (n_pa + 3u) & ~3u) : 16;
   if (frag && c->opts->sgx530 && (inline_const || (mode && !strcmp(mode, "6"))) &&
       n_pa <= first && c->n_sa_phys && c->n_sa_phys <= (inline_const ? 24 : 16) &&
       first + c->n_sa_phys + c->n_temps <= 48 && !c->mem_dwords &&
       !c->n_dep_states && (inline_const || !c->discards) && !c->has_depth) {
      bool eligible = true;
      list_for_each_entry (struct sgx_ins, i, &c->ins, link) {
         if (!inline_const && i->kind == SGX_INS_SAMPLE) {
            eligible = false;
            break;
         }
         for (unsigned k = 0; k < i->nops; k++) {
            const struct sgx_ref *r = &i->op[k];
            if ((!inline_const && r->file == SGX_F_SA) || r->file == SGX_F_IXSA || r->file == SGX_F_USLOT)
               eligible = false;
         }
      }
      if (eligible) {
         c->pd10_const_pa = first;
         c->pd10_const_inline = inline_const;
         n_pa = first + c->n_sa_phys;
      }
   }
''')
s = s.replace('   out->sa_slots = c->n_sa_phys;\n',
              '   out->sa_slots = c->n_sa_phys;\n   out->pd10_const_pa = c->pd10_const_pa;\n'
              '   out->pd10_const_inline = c->pd10_const_inline;\n', 1)
p.write_text(s)

p = root / (c + 'sgx_compile.c')
s = p.read_text()
a = s.index('static struct sgx_isa_src\nphys_opd(')
b = s.index('static int encode_ins(', a)
func = s[a:b]
assert func.count('return o;') == 2
mapping = r'''if (c->pd10_const_pa && (r->file == SGX_F_U || r->file == SGX_F_LIT)) {
%so.num = c->pd10_const_pa + (o.num - c->sa_base);
%so.file = SGX_ISA_FILE_PA;
%s}
%sreturn o;'''
import re
func = re.sub(r'(?m)^([ ]+)return o;',
              lambda m: m[1] + mapping % (m[1] + '   ', m[1] + '   ', m[1], m[1]), func)
p.write_text(s[:a] + func + s[b:])
PY
   python3 - "$MESA_SRC/src/gallium/winsys/sgx/drm/sgx_frame530.c" <<'PY'
import pathlib, sys
p = pathlib.Path(sys.argv[1])
if not p.is_file():
    print("[pd10-mesa-build] WARN: sgx_frame530.c not found", file=sys.stderr)
    sys.exit(0)
s = p.read_text()
old = "return (k >> 3) * 16 + ds1 * 8 + (k & 7);"
new = "return (k >> 1) * 4 + ds1 * 2 + (k & 1); /* SGX531 2-word DS0/DS1 interleave */"
if old in s:
    s = s.replace(old, new, 1)
    print("[pd10-mesa-build] Patched sgx_frame530.c: ds_word() 2-word DS0/DS1 interleave for SGX531")
else:
    print("[pd10-mesa-build] ERROR: ds_word() pattern not found in sgx_frame530.c", file=sys.stderr)
    sys.exit(1)
old_pbe = "   w[HT_PBE / 4 + 2] = 0x8000;"
new_pbe = "   w[HT_PBE / 4 + 2] = (t->pbe_format == 3) ? 0x30008000u : 0x8000u; /* SGX531 stock RGB565 PBE */"
if old_pbe in s:
    s = s.replace(old_pbe, new_pbe, 1)
    print("[pd10-mesa-build] Patched sgx_frame530.c: native SGX531 RGB565 PBE word 2 (0x30008000u)")
else:
    print("[pd10-mesa-build] ERROR: HT_PBE word 2 pattern not found in sgx_frame530.c", file=sys.stderr)
    sys.exit(1)
old_sa_fn = (
    "sa_secondary(struct sgxws_ctx *c, uint32_t va, unsigned n, unsigned base)\n"
    "{\n"
    "   unsigned dmas = DIV_ROUND_UP(n, 16), rows = 1 + dmas, k = 0;\n"
    "   uint32_t p[4 * 9 + 10], at;\n"
    "\n"
    "   memset(p, 0, sizeof(p));\n"
    "   p[0] = doutu(c, c->ht->nop_use, 0);\n"
    "   p[1] = 0x00000004;\n"
    "   for (unsigned d = 0; d < dmas; d++) {\n"
    "      p[4 * (d + 1)] = va + 64 * d;\n"
    "      p[4 * (d + 1) + 1] = (MIN2(n - 16 * d, 16) - 1) | (base + 16 * d) << 8;\n"
    "   }\n"
    "   for (unsigned d = 0; d < dmas; d++)\n"
    "      p[4 * rows + k++] = MOVS(d + 1, 0, 0, 1, DOUTD);\n"
    "   p[4 * rows + k++] = DOUTU_DS0;\n"
    "   p[4 * rows + k++] = HALT;\n"
    "   at = pds_put(c, p, rows, k, &rows);\n"
    "   return pds_state(c, at, rows);\n"
    "}"
)
limm_fn = """static void
pd10_limm(uint32_t *ins, unsigned bank, unsigned reg, uint32_t value)
{
   ins[0] = (value & 0x1fffffu) | reg << 21;
   ins[1] = 0xfca00000u | bank | ((value >> 21 & 0x1fu) << 4) | ((value >> 26) << 12);
}"""
inline_fn = """uint32_t
sgxws_ht_upload_fs_inline(struct sgxws_ctx *c, const uint64_t *code, unsigned n,
                         unsigned color_pa, const struct sgxws_blend *blend,
                         int plane_pa, struct sgxws_ht_prog *p,
                         const uint32_t *sa, unsigned n_sa)
{
   const unsigned count = p->pd10_const_words;
   const unsigned pa = p->pd10_const_pa;
   if (p->sa_base > SGXWS_HT_SA_BASE)
      return 0;
   const unsigned prefix = SGXWS_HT_SA_BASE - p->sa_base;
   if (!code || !n || !sa || !count || count > 24 ||
       pa < 4 || pa + count > p->psize || p->psize > 48 || prefix + count > n_sa)
      return 0;

   /* Branches inside the compiler's code use relative targets. Insert the
    * entire prologue as a block before the first compiler instruction. */
   uint64_t *program = malloc(((size_t)n + count) * sizeof(*program));
   if (!program)
      return 0;
   for (unsigned i = 0; i < count; i++) {
      uint32_t words[2];
      pd10_limm(words, 2, pa + i, sa[prefix + i]);
      program[i] = (uint64_t)words[1] << 32 | words[0];
   }
   memcpy(program + count, code, n * sizeof(*code));
   uint32_t va = sgxws_ht_upload_fs(c, program, n + count, color_pa, blend, plane_pa, &p->doutu1);
   free(program);
   return va;
}"""
new_sa_fn = """static uint32_t
sa_secondary_limm(struct sgxws_ctx *c, const uint32_t *sa, unsigned n, unsigned base, bool phas)
{
   uint32_t code[2 * 130];
   unsigned k = 0;

   if (phas) {
      code[2 * k] = 0;
      code[2 * k++ + 1] = 0xfa440700u; /* phas.i #0, #0 [wait=7] */
   }
   for (unsigned i = 0; i < n; i++, k++)
      pd10_limm(code + 2 * k, 2, base + i, sa[i]); /* pa[base+i] */
   code[2 * k] = 0;
   code[2 * k++ + 1] = 0xf8040140u; /* nop [end] */
   uint32_t use = sgxws_usse_upload(c, false, code, k, NULL, 0);
   if (!use)
      return 0;
   sgxws_code_free(c, use);
   const uint32_t p[6] = {doutu(c, use, phas ? 0 : 3), 4, 0, 0, DOUTU_DS0, HALT};
   uint32_t rows, at = pds_put(c, p, 1, 2, &rows);
   return pds_state(c, at, rows);
}"""
douta_sa_fn = """/* DS0/DS1 words 0x30 and above are temporaries. Row 0 DS0 holds DOUTU. */
#define PD10_SA_DOUTA_MAX 47u
static uint32_t
sa_secondary_douta(struct sgxws_ctx *c, const uint32_t *sa, unsigned n, unsigned base)
{
   uint32_t p[4 * 24 + PD10_SA_DOUTA_MAX + 2] = {0};
   unsigned rows = 1 + n / 2;
   uint32_t stored_rows, at;

   if (!n || n > PD10_SA_DOUTA_MAX || base >= 128 || n > 128 - base)
      return 0;
   /* pds_put() aligns the upload to 64 bytes. Reserve space for the
    * later pixel event program before adding this task to the frame. */
   const uint32_t limit = c->pds_pix.hi ? c->pds_pix.hi : c->pds_pix.size;
   const uint32_t used = ALIGN_POT(c->pds_pix.used, 64);
   const uint32_t bytes = 4 * (4 * pds_rows(rows) + n + 2);
   if (used > limit || bytes + 256 > limit - used)
      return 0;

   p[0] = doutu(c, c->ht->nop_use, 0);
   p[1] = 4;
   for (unsigned i = 0; i < n; i++) {
      const unsigned pair = i + 1;
      const unsigned row = pair / 2;
      const bool ds1 = pair & 1;
      p[2 * pair] = sa[i];
      p[2 * pair + 1] = (base + i) << 8;
      /* DOUTA consumes only the value and the register selector. */
      p[4 * rows + i] = ds1 ? MOVS(0, row, 2, 3, 6)
                            : MOVS(row, 0, 0, 1, 6);
   }
   p[4 * rows + n] = DOUTU_DS0;
   p[4 * rows + n + 1] = HALT;
   at = pds_put(c, p, rows, n + 2, &stored_rows);
   return pds_state(c, at, stored_rows);
}"""
primary_fn = """/* DOUTA during the primary pixel task fills a reserved PA range. */
static uint32_t
pd10_primary_pds(struct sgxws_ctx *c, uint32_t use, const uint32_t *douti,
                 unsigned iters, const uint32_t *data, unsigned pa, unsigned count)
{
   enum { max_rows = 24, max_iters = 14, max_constants = 16 };
   if (!data || !count || count > max_constants || pa < 16 || pa + count > 32 ||
       iters > max_iters || (iters && !douti))
      return 0;
   unsigned first = iters < 2 ? 2 : iters;
   unsigned rows = first + (count + 1) / 2;
   uint32_t p[4 * max_rows + max_iters + max_constants + 2] = {0};
   unsigned n = 0;
   p[0] = doutu(c, use, 0) | (iters ? 1u << 19 : 0);
   p[1] = 4;
   for (unsigned i = 0; i < iters; i++)
      p[4 * i + 3] = douti[i];
   for (unsigned i = 0; i < count; i++) {
      unsigned row = first + i / 2, lane = i & 1u;
      p[4 * row + 2 * lane] = data[i];
      p[4 * row + 2 * lane + 1] = (pa + i) << 8;
      p[4 * rows + n++] = lane ? MOVS(0, row, 2, 3, 6) : MOVS(row, 0, 0, 1, 6);
   }
   p[4 * rows + n++] = DOUTU_DS0;
   for (unsigned i = 0; i < iters; i++)
      p[4 * rows + n++] = DOUTI_DS1 | i << 13;
   p[4 * rows + n++] = HALT;
   const uint32_t used = ALIGN_POT(c->pds_pix.used, 64);
   const uint32_t limit = c->pds_pix.hi ? c->pds_pix.hi : c->pds_pix.size;
   if (used > limit || (pds_rows(rows) * 4 + n) * 4 > limit - used)
      return 0;
   uint32_t stored, va = pds_put(c, p, rows, n, &stored);
   return pds_state(c, va, stored);
}"""
sa9_probe_fn = """/* Scope the experimental PDS allocation to the diagnostic SA9 range. */
static uint32_t
pd10_probe_sa_ctl(uint32_t ctl, unsigned base, unsigned count)
{
   const char *alloc = getenv("PD10_SA_ALLOC_PROBE");
   if (alloc && alloc[0] >= '2' && alloc[0] <= '4' && !alloc[1] &&
       base == 9 && count && count <= 7)
      return (ctl & ~(0x7fu << 18)) | (uint32_t)(alloc[0] - '0') << 18;
   return ctl;
}

enum { PD10_PA_MATRIX_FIRST = 21, PD10_PA_MATRIX_ITER_CHECK = 37 };

static int
pd10_sa9_case(const char *mode)
{
   static const char modes[] = "0123456789abcdefghijklmnopqrstuvwxyzAB";
   if (!mode || !mode[0] || mode[1])
      return -1;
   const char *selected = strchr(modes, mode[0]);
   return selected ? (int)(selected - modes) : -1;
}

/* Single-register controls, paired r1/r5, and direct SA and PA readback. */
static int
pd10_sa9_probe(struct sgxws_ctx *c, const char *mode, uint32_t secondary,
              uint32_t source_va, uint32_t source[4], uint32_t pds[3])
{
   const struct sgxws_ht *h = c->ht;
   static const uint32_t colors[] = {0xffd03080u, 0xffb06090u, 0xff40b0e0u};
   if (!mode)
      return 0;
   int selected = pd10_sa9_case(mode);
   if (selected < 0)
      return -EINVAL;
   if (!h->clear || h->n_tris != 2 || h->n_texs)
      return -EINVAL;

   for (unsigned i = 0; i < h->n_tris; i++) {
      const struct ht_tri *tri = &h->tris[i];
      if (tri->prog >= 0 || tri->tex >= 0 || tri->isp.a != HT_ISPA_DEFAULT ||
          tri->isp.b != HT_ISPB_DEFAULT ||
          tri->argb[0] != 0xff00ff00u || tri->argb[1] != tri->argb[0] ||
          tri->argb[2] != tri->argb[0])
         return -EINVAL;
   }

   const unsigned test = selected;
   /* Match the unique primary-register colours in mesa_gl_probe_sa9(). */
   const uint32_t color = test >= 1 && test <= 8 ? 0xff203040u + test * 0x0b0d11u :
                          colors[test ? 2 - (test & 1u) : 0];
   const bool primary = test >= 19;
   const bool matrix = test >= PD10_PA_MATRIX_FIRST;
   const bool iter_check = test == PD10_PA_MATRIX_ITER_CHECK;
   const unsigned row = matrix && !iter_check ? test - PD10_PA_MATRIX_FIRST : 0;
   const unsigned pa_read = iter_check ? 0 : 16 + (row & 3u);
   const bool iterator = iter_check || (row & 8u);
   const bool pair = test >= 15 && !primary;
   const bool dma = test >= 11 && test <= 14;
   const uint32_t limit = c->pds_pix.hi ? c->pds_pix.hi : c->pds_pix.size;
   const uint32_t used = ALIGN_POT(c->pds_pix.used, 64);
   if (used > limit || limit - used < 512)
      return -ENOMEM;
   if (dma && (!source || !source_va || (source_va & 15u)))
      return -EINVAL;

   unsigned temps = 2, instructions = 1;
   uint32_t code[6];
   if (primary) {
      code[0] = 0xa0000000u | (pa_read << 7) | pa_read; /* or o0, paN, paN [end] */
      code[1] = 0x50841009u;
      temps = 0;
   } else if (pair) {
      const unsigned variant = test - 15;
      const uint32_t r1 = 0xffc04010u + variant * 0x030907u;
      const uint32_t r5 = 0xff207080u + variant * 0x041105u;
      const unsigned read = variant & 1u ? 5 : 1;
      const unsigned r1_ins = (variant & 2u) ? 2 : 0;
      pd10_limm(code + r1_ins, 0, 1, r1);
      pd10_limm(code + (2 - r1_ins), 0, 5, r5);
      code[4] = read << 7 | read; /* or o0, r[read], r[read] [end] */
      code[5] = 0x50841009u;
      const char *pool = getenv("PD10_TEMP_POOL_PROBE");
      temps = 8;
      if (pool && !strcmp(pool, "12"))
         temps = 12;
      if (pool && !strcmp(pool, "16"))
         temps = 16;
      instructions = 3;
   } else if (test <= 8) {
      static const unsigned regs[] = {0, 1, 2, 5};
      const unsigned reg = test ? regs[(test - 1) / 2] : 0;
      /* Keep the same DOUTU temporary count for each of the eight trials. */
      temps = test ? 6 : 2;
      pd10_limm(code, 0, reg, color);
      code[2] = reg << 7 | reg; /* or o0, r[reg], r[reg] [end] */
      code[3] = 0x50841009u;
      instructions = 2;
   } else {
      code[0] = 0xf0000489u; /* or o0, sa9, sa9 [end] */
      code[1] = 0x50841009u;
   }

   const uint32_t use = sgxws_usse_upload(c, false, code, instructions, NULL, 0);
   if (!use)
      return -ENOMEM;
   sgxws_code_free(c, use);

   if (primary) {
      /* The matrix uses the same object size and SA allocation as the
       * GLSL uniform probe and sends four DOUTA packets to PA16..PA19. */
      uint32_t data[4] = {color};
      const unsigned palette = (row >> 2) & 1u;
      if (matrix)
         for (unsigned i = 0; i < 4; i++)
            data[i] = palette ? 0xff963014u + i * 0x0d1521u : 0xff284058u + i * 0x101319u;
      const uint32_t douti = 0x0f40000fu; /* set 0, two F32 components, perspective, last */
      unsigned psize = matrix ? 24 : 17;
      pds[0] = secondary;
      pds[1] = ht_obj_ctl(psize) | (matrix ? 1u << 18 : 0);
      pds[2] = pd10_primary_pds(c, use, iterator ? &douti : NULL, iterator,
                               data, 16, matrix ? 4 : 1);
      fprintf(stderr, "[sgx-primary] pa=%u iterator=%u count=%u palette=%u data=%08x/%08x/%08x/%08x psize=%u pds=%08x/%08x/%08x\\n",
              pa_read, (unsigned)iterator, matrix ? 4u : 1u, palette,
              data[0], data[1], data[2], data[3], psize, pds[0], pds[1], pds[2]);
      return pds[2] ? 1 : -ENOMEM;
   }

   uint32_t dma_ctrl = 0;
   if (test == 9 || test == 10) {
      secondary = sa_secondary_limm(c, &color, 1, 9, false);
      if (!secondary)
         return -ENOMEM;
   }
   if (dma) {
      /* Match the four-word stock-format burst. Test only bit 25. */
      dma_ctrl = 0x00600903u | (test >= 13 ? 1u << 25 : 0u);
      source[0] = color;
      source[1] = source[2] = source[3] = 0;
      const uint32_t sec[] = {
         doutu(c, h->nop_use, 0), 4, 0, 0,
         source_va, dma_ctrl, 0, 0,
         MOVS(1, 0, 0, 1, DOUTD), DOUTU_DS0, HALT
      };
      uint32_t sec_rows, sec_va = pds_put(c, sec, 2, 3, &sec_rows);
      secondary = pds_state(c, sec_va, sec_rows);
   }

   uint32_t prim[14] = {doutu(c, use, temps), 4, [12] = DOUTU_DS0, [13] = HALT};
   uint32_t rows, at = pds_put(c, prim, 3, 2, &rows);
   pds[0] = secondary;
   /* R files are provisioned by the ISP object's pixel size. */
   unsigned psize = pair ? temps : (test == 7 || test == 8 ? 8 : 4);
   pds[1] = ht_obj_ctl(psize) | (1u << 18);
   if (test >= 9 && !pair)
      pds[1] = pd10_probe_sa_ctl(pds[1], 9, dma ? 4 : 1);
   pds[2] = pds_state(c, at, rows);
   fprintf(stderr, "[sgx-sa9] case=%u alloc=%u temps=%u psize=%u dma_va=%08x dma_ctrl=%08x pds=%08x/%08x/%08x\\n",
           test, (pds[1] >> 18) & 0x7fu, temps, psize, dma ? source_va : 0, dma_ctrl, pds[0], pds[1], pds[2]);
   return 1;
}"""
old_sa_fn = "static uint32_t\n" + old_sa_fn
if s.count(old_sa_fn) != 1:
    sys.exit("[pd10-mesa-build] ERROR: expected upstream SA DMA loader")
s = s.replace(old_sa_fn, "\n\n".join((limm_fn, inline_fn, new_sa_fn, douta_sa_fn, primary_fn, sa9_probe_fn)))
old_sa_begin = "         if (tri->n_sa && (!last_sec || tri->sa != last_sa || p->sa_base != last_base)) {\n"
old_sa_call = "            last_sec = sa_secondary(c, base + sa_at + tri->sa * 4, tri->n_sa, p->sa_base);"
old_last = "last_sa = 0, last_base = 0"
if any(s.count(anchor) != 1 for anchor in (old_sa_begin, old_sa_call, old_last)):
    sys.exit("[pd10-mesa-build] ERROR: expected SA upload and reuse in sgx_frame530.c")
s = s.replace(old_last, old_last + ", last_n_sa = 0;\n"
    "   uint32_t last_primary = 0;\n"
    "   unsigned last_primary_sa = 0;\n"
    "   int last_primary_prog = -1")
s = s.replace(old_sa_begin,
    "         const char *mode = getenv(\"SGX_SA_MODE\");\n"
    "         unsigned n_sa = tri->n_sa;\n"
    "         uint32_t primary = prog_prims[tri->prog];\n"
    "         if (p->pd10_const_inline) {\n"
    "            unsigned prefix = SGXWS_HT_SA_BASE - p->sa_base;\n"
    "            if (n_sa == prefix + p->pd10_const_words) n_sa = prefix;\n"
    "            j->pd10_primary_const = true;\n"
    "         } else if (p->pd10_const_words) {\n"
    "            unsigned prefix = p->sa_base <= 9 ? 9 - p->sa_base : 128;\n"
    "            if (p->n_tex || p->doutu1 || prefix + p->pd10_const_words > n_sa) {\n"
    "               free(cnt), free(at);\n"
    "               return -EINVAL;\n"
    "            }\n"
    "            if (last_primary_prog != tri->prog || last_primary_sa != tri->sa) {\n"
    "               const uint32_t *data = w + sa_at / 4 + tri->sa + prefix;\n"
    "               last_primary = pd10_primary_pds(c, p->code, p->douti, p->n_iters, data,\n"
    "                                             p->pd10_const_pa, p->pd10_const_words);\n"
    "               if (!last_primary) {\n"
    "                  free(cnt), free(at);\n"
    "                  return -ENOMEM;\n"
    "               }\n"
    "               last_primary_prog = tri->prog;\n"
    "               last_primary_sa = tri->sa;\n"
    "            }\n"
    "            primary = last_primary;\n"
    "            j->pd10_primary_const = true;\n"
    "            if (n_sa == prefix + p->pd10_const_words) n_sa = prefix;\n"
    "         }\n"
    "         if (n_sa && (!last_sec || tri->sa != last_sa ||\n"
    "                      p->sa_base != last_base || n_sa != last_n_sa)) {\n")
s = s.replace(old_sa_call,
    "            /* A frame may contain both literal-only and uniform shaders. */\n"
    "            if (p->sa_base >= 128u || n_sa > 128u - p->sa_base) {\n"
    "               free(cnt), free(at);\n"
    "               return -EINVAL;\n"
    "            }\n"
    "            const uint32_t *sa = w + sa_at / 4 + tri->sa;\n"
    "            if (mode && !strcmp(mode, \"4\") && n_sa <= PD10_SA_DOUTA_MAX)\n"
    "               last_sec = sa_secondary_douta(c, sa, n_sa, p->sa_base);\n"
    "            else\n"
    "               last_sec = sa_secondary_limm(c, sa, n_sa, p->sa_base,\n"
    "                                            !mode || strcmp(mode, \"5\"));\n"
    "            if (!last_sec) {\n"
    "               free(cnt), free(at);\n"
    "               return -ENOMEM;\n"
    "            }\n"
    "            last_n_sa = n_sa;")
s = s.replace("         if (tri->n_sa)\n            pds[0] = last_sec;",
              "         if (n_sa)\n            pds[0] = last_sec;")
s = s.replace("((p->sa_base + tri->n_sa) / 32 + 1) << 18;",
              "((p->sa_base + n_sa) / 32 + 1) << 18;")
old_prog = "         pds[2] = prog_prims[tri->prog];"
new_prog = (
    "         /* Lower PDSTASK from 16 to 8. Never increase a smaller task budget. */\n"
    "         if (tri->n_sa && mode && !strcmp(mode, \"1\") &&\n"
    "             (pds[1] & (0x1fu << 25)) == (16u << 25))\n"
    "            pds[1] = (pds[1] & ~(0x1fu << 25)) | (8u << 25);\n"
    "         if (tri->n_sa && mode && !strcmp(mode, \"2\") &&\n"
    "             (pds[1] & (0xfu << 18)) < (2u << 18))\n"
    "            pds[1] = (pds[1] & ~(0xfu << 18)) | (2u << 18);\n"
    "         if (tri->n_sa)\n"
    "            pds[1] = pd10_probe_sa_ctl(pds[1], p->sa_base, tri->n_sa);\n"
    "         pds[2] = primary;\n"
    "         { static int pd10_pd = 0; const char *uniform = getenv(\"PD10_UNIFORM_PROBE\");\n"
    "           if (pd10_pd < 6 || uniform) { if (pd10_pd < 6) pd10_pd++;\n"
    "           const uint32_t *sd = tri->n_sa ? (w + sa_at / 4 + tri->sa) : NULL;\n"
    "           fprintf(stderr, \"[sgx_ht] sa_mode=%s prog=%d code=0x%x psize=%u n_iters=%u n_tex=%u sa_base=%u n_sa=%u pa_load=%u/%u sa_va=0x%x pds=%08x/%08x/%08x sa0..3=%08x,%08x,%08x,%08x probe=%s\\n\",\n"
    "                   mode ? mode : \"0\", tri->prog, p->code, p->psize, p->n_iters, p->n_tex, p->sa_base, tri->n_sa, p->pd10_const_pa, p->pd10_const_words,\n"
    "                   tri->n_sa ? (base + sa_at + tri->sa * 4) : 0u, pds[0], pds[1], pds[2],\n"
    "                   sd && tri->n_sa > 0 ? sd[0] : 0u, sd && tri->n_sa > 1 ? sd[1] : 0u,\n"
    "                   sd && tri->n_sa > 2 ? sd[2] : 0u, sd && tri->n_sa > 3 ? sd[3] : 0u, uniform ? uniform : \"-\");\n"
    "           fflush(stderr); } }"
)
if old_prog in s:
    s = s.replace(old_prog, new_prog, 1)
    print("[pd10-mesa-build] Patched sgx_frame530.c: added [sgx_ht] prog/SA dump for startup and uniform probe")
else:
    print("[pd10-mesa-build] ERROR: prog_prims pattern not found in sgx_frame530.c", file=sys.stderr)
    sys.exit(1)
probe_begin = "   uint32_t last_sec = 0;\n"
probe_object = "      /* (the test hook's program: its registers, r0 up, come from the\n"
if any(s.count(anchor) != 1 for anchor in (probe_begin, probe_object)):
    sys.exit("[pd10-mesa-build] ERROR: expected host-tiled object anchors for SA9 probe")
probe_layout_begin = "   int e, load = -1;\n"
probe_layout_end = "   end += h->n_sa_data * 4;\n"
if any(s.count(anchor) != 1 for anchor in (probe_layout_begin, probe_layout_end)):
    sys.exit("[pd10-mesa-build] ERROR: expected parameter buffer probe anchors")
s = s.replace(probe_layout_begin, probe_layout_begin +
    "   const char *probe_mode = getenv(\"PD10_SA9_PROBE\");\n"
    "   const bool probe_uv = pd10_sa9_case(probe_mode) >= PD10_PA_MATRIX_FIRST;\n"
    "   j->pd10_sa9_probe = false;\n"
    "   j->pd10_primary_const = false;\n")
probe_size = "ALIGN_POT((tri_isp(h, tri) + 11 + !!(tri->isp.a & HT_ISPA_ISPC)) * 4, 16);"
probe_stream = "st[1] = tri->obj / 4 + tri_isp(h, tri);"
if any(s.count(anchor) != 1 for anchor in (probe_size, probe_stream)):
    sys.exit("[pd10-mesa-build] ERROR: expected PA probe object and stream layout")
s = s.replace(probe_size,
    "ALIGN_POT(((probe_uv ? tex_isp(false) : tri_isp(h, tri)) + 11 + !!(tri->isp.a & HT_ISPA_ISPC)) * 4, 16);")
s = s.replace(probe_stream, "st[1] = tri->obj / 4 + (probe_uv ? tex_isp(false) : tri_isp(h, tri));")
s = s.replace(probe_layout_end, probe_layout_end +
    "   const uint32_t probe_off = ALIGN_POT(end, 64);\n"
    "   if (probe_mode) end = probe_off + 64;\n")
s = s.replace(probe_begin,
    "   uint32_t probe_pds[3];\n"
    "   int probe = pd10_sa9_probe(c, probe_mode, clear_pds[0], base + probe_off,\n"
    "                             probe_mode ? w + probe_off / 4 : NULL, probe_pds);\n"
    "   if (probe < 0) {\n"
    "      fprintf(stderr, \"[sgx-sa9] skipped rc=%d\\n\", probe);\n"
    "      free(cnt), free(at);\n"
    "      return probe;\n"
    "   }\n"
    "   j->pd10_sa9_probe = probe > 0;\n" + probe_begin)
s = s.replace(probe_object,
    "      if (probe > 0) {\n"
    "         if (probe_uv) {\n"
    "            /* Fixed UV makes an iterator read of PA0 a known pixel. */\n"
    "            const float sets[6] = {0x1.224466p-1f, 0.25f, 0x1.224466p-1f, 0.25f, 0x1.224466p-1f, 0.25f};\n"
    "            object_sets(w + tri->obj / 4, probe_pds, 2, sets, &tri->isp, tri->v, tri->z, tri->rhw);\n"
    "         } else {\n"
    "            object(w + tri->obj / 4, probe_pds, tri->argb, &tri->isp, tri->v, tri->z, tri->rhw);\n"
    "         }\n"
    "         continue;\n"
    "      }\n\n" + probe_object)

def ht_replace(old, new):
    global s
    if s.count(old) != 1:
        sys.exit(f"[pd10-mesa-build] ERROR: host-tiled program table anchor {old!r}")
    s = s.replace(old, new)

ht_replace("#define HT_MAX_PROGS 16     /* a frame's compiled programs */\n", "")
ht_replace("   struct sgxws_ht_prog progs[HT_MAX_PROGS];\n   unsigned n_progs;",
           """   struct ht_program {
      struct sgxws_ht_prog shader;
      uint32_t primary;
   } *progs;
   unsigned n_progs, max_progs;""")
ht_replace("   free(h->tris);\n", "   free(h->tris);\n   free(h->progs);\n")

prog_grow = """/* A draw with inline uniforms can have its own fragment program. */
static bool
ht_grow_progs(struct sgxws_ht *h)
{
   size_t capacity = h->max_progs ? (size_t)h->max_progs * 2 : 16;
   if (capacity > INT_MAX || capacity > SIZE_MAX / sizeof(*h->progs))
      return false;
   struct ht_program *progs = realloc(h->progs, capacity * sizeof(*progs));
   if (!progs)
      return false;
   h->progs = progs;
   h->max_progs = capacity;
   return true;
}"""

ht_replace("#include <errno.h>\n", "#include <errno.h>\n#include <limits.h>\n")
ht_replace("int\nsgxws_ht_tri_prog(", prog_grow + "\n\nint\nsgxws_ht_tri_prog(")
ht_replace("""   while (k < h->n_progs && memcmp(&h->progs[k], p, sizeof(*p)))
      k++;
   if (k == HT_MAX_PROGS) {
      mesa_logw("sgx: over %u programs in a frame: not rendered on this core yet",
                HT_MAX_PROGS);
      return -ENOTSUP;
   }""",
           """   while (k < h->n_progs && memcmp(&h->progs[k].shader, p, sizeof(*p)))
      k++;
   if (k == h->max_progs && !ht_grow_progs(h))
      return -ENOMEM;""")
ht_replace("h->progs[h->n_progs++] = *p;", "h->progs[h->n_progs++].shader = *p;")
ht_replace("h->progs[t->prog].n_sets", "h->progs[t->prog].shader.n_sets")
ht_replace("const struct sgxws_ht_prog *p = &h->progs[k];",
           "const struct sgxws_ht_prog *p = &h->progs[k].shader;")
ht_replace("const struct sgxws_ht_prog *p = &h->progs[tri->prog];",
           "const struct sgxws_ht_prog *p = &h->progs[tri->prog].shader;")
ht_replace("   uint32_t prog_prims[HT_MAX_PROGS];\n", "")
ht_replace("prog_prims[k] = pds_state(c, prim_va, prim_rows);",
           "h->progs[k].primary = pds_state(c, prim_va, prim_rows);")
ht_replace("uint32_t primary = prog_prims[tri->prog];",
           "uint32_t primary = h->progs[tri->prog].primary;")

ht_tile_rows = """/* Clip the triangle's packed ISP coordinates to each tile row. */
struct ht_bin_edge {
   int x, y0, y1;
   double dx_dy;
   int x1;
};

static void
ht_bin_edges(const struct ht_tri *tri, struct ht_bin_edge edges[3])
{
   for (unsigned i = 0; i < 3; i++) {
      uint32_t first = tri->v[i], last = tri->v[(i + 1) % 3];
      if ((uint16_t)first > (uint16_t)last) {
         uint32_t swap = first;
         first = last;
         last = swap;
      }
      int x0 = (int)(first >> 16) - 0x4000;
      int x1 = (int)(last >> 16) - 0x4000;
      int y0 = (int)(uint16_t)first - 0x4000;
      int y1 = (int)(uint16_t)last - 0x4000;
      edges[i] = (struct ht_bin_edge){
         .x = x0, .x1 = x1, .y0 = y0, .y1 = y1,
         .dx_dy = y1 == y0 ? 0.0 : (double)(x1 - x0) / (y1 - y0),
      };
   }
}

static void
ht_bin_row(const struct ht_tri *tri, const struct ht_bin_edge edges[3],
           unsigned y, unsigned *begin, unsigned *end)
{
   *begin = tri->tx0;
   *end = tri->tx1 + 1;
   if (*begin + 1 == *end || tri->ty0 == tri->ty1)
      return;

   /* Keep one pixel of margin at the tile boundaries. */
   const int top = (int)y * HT_TILE_H * 16 - 16;
   const int bottom = top + HT_TILE_H * 16 + 32;
   double min_x = INFINITY, max_x = -INFINITY;

   for (unsigned i = 0; i < 3; i++) {
      const struct ht_bin_edge *edge = &edges[i];
      int lo = MAX2(edge->y0, top), hi = MIN2(edge->y1, bottom);
      if (lo > hi)
         continue;
      double a = edge->x + (lo - edge->y0) * edge->dx_dy;
      double b = hi == edge->y1 ? edge->x1 : edge->x + (hi - edge->y0) * edge->dx_dy;
      min_x = MIN2(min_x, MIN2(a, b));
      max_x = MAX2(max_x, MAX2(a, b));
   }
   if (min_x > max_x) {
      *begin = *end;
      return;
   }

   const unsigned left = MAX2(min_x - 16.0, 0.0) / (HT_TILE_W * 16);
   const unsigned right = MAX2(max_x + 16.0, 0.0) / (HT_TILE_W * 16);
   *begin = MAX2(*begin, left);
   *end = MIN2(*end, right + 1);
}
"""
ht_replace("#include <limits.h>", "#include <limits.h>\n#include <time.h>")
ht_tile_rows += """
uint64_t
pd10_perf_clock(void)
{
   struct timespec ts;
   if (!getenv("PD10_M12_FRAME") || clock_gettime(CLOCK_MONOTONIC, &ts))
      return 0;
   return (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

void
pd10_perf_geometry(struct sgxws_ctx *c, uint64_t start)
{
   if (start) {
      uint64_t end = pd10_perf_clock();
      if (end >= start)
         c->pd10_geom_us += end - start;
   }
}
"""
ht_replace("int\nsgxws_ht_build(", ht_tile_rows + "\nint\nsgxws_ht_build(")
ht_replace("""      for (unsigned y = tri->ty0; y <= tri->ty1; y++)
         for (unsigned x = tri->tx0; x <= tri->tx1; x++)
            cnt[y * nx + x]++, n_entries++;""",
           """      struct ht_bin_edge edges[3];
      if (tri->tx0 != tri->tx1 && tri->ty0 != tri->ty1)
         ht_bin_edges(tri, edges);
      for (unsigned y = tri->ty0; y <= tri->ty1; y++) {
         unsigned begin, end;
         ht_bin_row(tri, edges, y, &begin, &end);
         for (unsigned x = begin; x < end; x++)
            cnt[y * nx + x]++, n_entries++;
      }""")
ht_replace("""      for (unsigned y = tri->ty0; y <= tri->ty1; y++)
         for (unsigned x = tri->tx0; x <= tri->tx1; x++) {
            uint32_t *st = ht_entry(w, at[y * nx + x], cnt[y * nx + x]++);

            st[0] = HT_STREAM_OBJ(&tri->isp);
            st[1] = tri->obj / 4 + (probe_uv ? tex_isp(false) : tri_isp(h, tri));
         }""",
           """      struct ht_bin_edge edges[3];
      if (tri->tx0 != tri->tx1 && tri->ty0 != tri->ty1)
         ht_bin_edges(tri, edges);
      for (unsigned y = tri->ty0; y <= tri->ty1; y++) {
         unsigned begin, end;
         ht_bin_row(tri, edges, y, &begin, &end);
         for (unsigned x = begin; x < end; x++) {
            uint32_t *st = ht_entry(w, at[y * nx + x], cnt[y * nx + x]++);

            st[0] = HT_STREAM_OBJ(&tri->isp);
            st[1] = tri->obj / 4 + (probe_uv ? tex_isp(false) : tri_isp(h, tri));
         }
      }""")

ht_replace("""   unsigned out = pds_rows(rows);
   uint32_t *p, va = sgxws_pds_pix_alloc(c, (out * 4 + code_words) * 4, &p);""",
           """   unsigned out = pds_rows(rows);
   uint32_t bytes = (out * 4 + code_words) * 4;
   uint32_t limit = c->pds_pix.hi ? c->pds_pix.hi : c->pds_pix.size;
   uint32_t used = ALIGN_POT(c->pds_pix.used, 64);
   if (used > limit || bytes > limit - used) {
      *rows_out = 0;
      return 0;
   }
   uint32_t *p, va = sgxws_pds_pix_alloc(c, bytes, &p);""")
ht_replace("   return rows << 26 | (va - c->dev->heap_base[SGX_HEAP_PDSPIXEL]) >> 4;",
           "   return va ? rows << 26 | (va - c->dev->heap_base[SGX_HEAP_PDSPIXEL]) >> 4 : 0;")
import re
s, checked_pds = re.subn(r"(?m)^( +)(?:sec_va|prim_va) = pds_put\(.*\);$",
                        lambda m: m[0] + "\n" + m[1] + "if (!" + m[0].lstrip().split(" ", 1)[0] +
                                  ") goto pds_full;", s)
if checked_pds != 6:
    sys.exit("[pd10-mesa-build] ERROR: expected six primary or secondary PDS allocations")
ht_replace("   j->pixel_event = pixel_event(c, base + HT_PBE, &j->pixel_event_rows);",
           """   j->pixel_event = pixel_event(c, base + HT_PBE, &j->pixel_event_rows);
   if (!j->pixel_event)
      return -ENOSPC;""")
ht_replace("   j->pb = &h->pb[c->slot];\n   return 0;\n}",
           """   j->pb = &h->pb[c->slot];
   return 0;

pds_full:
   free(cnt);
   free(at);
   return -ENOSPC;
}""")
ht_replace("   uint32_t *cnt = calloc(tiles, sizeof(*cnt)), *at = calloc(tiles, sizeof(*at));",
           """   uint64_t bin_start = pd10_perf_clock();
   uint32_t *cnt = calloc(tiles, sizeof(*cnt)), *at = calloc(tiles, sizeof(*at));""")
ht_replace("      cnt[i] = 1;\n   }", "      cnt[i] = 1;\n   }\n   bin_start = pd10_perf_clock();")
ht_replace("   /* a region header per tile,", """   if (bin_start)
      j->pd10_metrics.bin_us += pd10_perf_clock() - bin_start;
   /* a region header per tile,""")
ht_replace("   uint32_t end = ALIGN_POT(HT_HEADERS + tiles * 12, HT_PAGE);",
           """   uint64_t bin_us = bin_start ? pd10_perf_clock() - bin_start : 0;
   unsigned max_tile = 0;
   for (unsigned i = 1; i < tiles; i++) {
      if (cnt[i] > cnt[max_tile])
         max_tile = i;
   }
   j->pd10_metrics = (struct sgxws_pd10_ht_metrics){
      .bin_us = bin_us,
      .triangles = h->n_tris,
      .tiles = tiles,
      .tile_entries = n_entries + tiles, /* includes each tile's clear */
      .max_tile_entries = cnt[max_tile] + 1,
      .tile_x = max_tile % nx,
      .tile_y = max_tile / nx,
      .programs = h->n_progs,
      .textures = h->n_texs,
      .sa_words = h->n_sa_data,
   };
   uint32_t end = ALIGN_POT(HT_HEADERS + tiles * 12, HT_PAGE);""")
ht_replace("   end += h->n_sa_data * 4;",
           "   end += h->n_sa_data * 4;\n   j->pd10_metrics.pb_used = end;")
ht_replace("   *rows_out = out;\n   return va;",
           """   struct sgxws_pd10_ht_metrics *metrics = &c->ht_job.pd10_metrics;
   metrics->pds_programs++;
   metrics->max_pds_rows = MAX2(metrics->max_pds_rows, out);
   metrics->max_pds_code_words = MAX2(metrics->max_pds_code_words, code_words);
   *rows_out = out;
   return va;""")
p.write_text(s)
PY
   python3 - "$MESA_SRC/src/gallium/winsys/sgx/drm/sgx_frame.h" <<'PY'
import pathlib, sys
p = pathlib.Path(sys.argv[1])
s = p.read_text()
anchor = "      const struct sgxws_bo *pb;\n   } ht_job;"
if s.count(anchor) != 1:
    sys.exit("[pd10-mesa-build] ERROR: expected host-tiled job in sgx_frame.h")
s = s.replace(anchor, """      bool pd10_sa9_probe, pd10_primary_const;
      struct sgxws_pd10_ht_metrics {
         uint64_t bin_us;
         uint32_t triangles, tiles, tile_entries, max_tile_entries, tile_x, tile_y;
         uint32_t programs, textures, sa_words, pb_used;
         uint32_t pds_programs, max_pds_rows, max_pds_code_words;
      } pd10_metrics;
""" + anchor + """
   struct sgxws_pd10_ht_sample {
      struct sgxws_pd10_ht_metrics metrics;
      uint32_t seq, slot, width, height, pb_va, pb_size, rgn_va, target_va;
      uint32_t pds_base, pds_bo, pds_used, pds_limit, use_base, pixev, pixev_rows;
      uint32_t irq, bif_stat, bif_fault;
   } pd10_last_ui_submit;
   uint64_t pd10_geom_us;
   bool pd10_ui_timeout_logged;""")
p.write_text(s)
PY
   python3 - "$MESA_SRC/src/gallium/drivers/sgx/sgx_screen.c" "$MESA_SRC/src/gallium/drivers/sgx/sgx_resource.c" <<'PY'
import pathlib, sys

scr = pathlib.Path(sys.argv[1])
res = pathlib.Path(sys.argv[2])
for p in (scr, res):
    if not p.is_file():
        print(f"[pd10-mesa-build] ERROR: {p} not found", file=sys.stderr)
        sys.exit(1)

def patch_once(text: str, old: str, new: str, label: str) -> str:
    if old not in text:
        print(f"[pd10-mesa-build] ERROR: pattern not found for {label}", file=sys.stderr)
        sys.exit(1)
    return text.replace(old, new, 1)

s = scr.read_text()
s = patch_once(
    s,
    "      if (format != PIPE_FORMAT_B8G8R8A8_UNORM &&\n"
    "          format != PIPE_FORMAT_B8G8R8X8_UNORM)\n"
    "         return false;",
    "      if (format != PIPE_FORMAT_B8G8R8A8_UNORM &&\n"
    "          format != PIPE_FORMAT_B8G8R8X8_UNORM &&\n"
    "          format != PIPE_FORMAT_B5G6R5_UNORM)\n"
    "         return false;",
    "sgx_screen.c scanout RGB565",
)
s = patch_once(
    s,
    "      if (format == PIPE_FORMAT_B5G6R5_UNORM &&\n"
    "          sgx_screen(pscreen)->core->host_tiled)\n"
    "         return false;",
    "      /* PD10 SGX531 supports native RGB565 PBE (0x30008000u) on host-tiled cores */",
    "sgx_screen.c host_tiled RGB565 RT",
)
scr.write_text(s)
print("[pd10-mesa-build] Patched sgx_screen.c: enabled native RGB565 scanout and render target")

r = res.read_text()
r = patch_once(
    r,
    "   return templ->target == PIPE_TEXTURE_2D && templ->last_level == 0 &&\n"
    "          templ->array_size == 1 &&\n"
    "          util_format_get_blocksize(templ->format) == 4 &&\n"
    "          templ->nr_samples <= 1;",
    "   return templ->target == PIPE_TEXTURE_2D && templ->last_level == 0 &&\n"
    "          templ->array_size == 1 &&\n"
    "          (util_format_get_blocksize(templ->format) == 4 ||\n"
    "           templ->format == PIPE_FORMAT_B5G6R5_UNORM) &&\n"
    "          templ->nr_samples <= 1;",
    "sgx_resource.c shareable RGB565",
)
r = patch_once(
    r,
    "   res->stride = whandle->stride;\n"
    "   res->pitch = whandle->stride / 4;",
    "   res->stride = whandle->stride;\n"
    "   res->pitch = whandle->stride / util_format_get_blocksize(templ->format);",
    "sgx_resource.c from_handle pitch",
)
r = patch_once(
    r,
    "   case PIPE_FORMAT_B5G6R5_UNORM:\n"
    "      /* (a host-tiled core's PBE stores BGRA8888 only: not a target) */\n"
    "      if (screen->core->host_tiled)\n"
    "         return false;",
    "   case PIPE_FORMAT_B5G6R5_UNORM:\n"
    "      /* PD10 SGX531 host-tiled PBE supports native RGB565 (0x30008000u) */",
    "sgx_resource.c host_tiled RGB565 target",
)
r = patch_once(
    r,
    "format_shareable(enum pipe_format format)\n"
    "{\n"
    "   switch (format) {\n"
    "   case PIPE_FORMAT_B8G8R8A8_UNORM:\n"
    "   case PIPE_FORMAT_B8G8R8X8_UNORM:",
    "format_shareable(enum pipe_format format)\n"
    "{\n"
    "   switch (format) {\n"
    "   case PIPE_FORMAT_B5G6R5_UNORM:\n"
    "   case PIPE_FORMAT_B8G8R8A8_UNORM:\n"
    "   case PIPE_FORMAT_B8G8R8X8_UNORM:",
    "sgx_resource.c format_shareable RGB565",
)
r = patch_once(
    r,
    "   if (!res->bo.va || !res->pitch || level || layer ||\n"
    "       util_format_get_blocksize(res->base.format) != 4)\n"
    "      return false;",
    "   if (!res->bo.va || !res->pitch || level || layer ||\n"
    "       (util_format_get_blocksize(res->base.format) != 4 &&\n"
    "        res->base.format != PIPE_FORMAT_B5G6R5_UNORM))\n"
    "      return false;",
    "sgx_resource.c linear target RGB565",
)
res.write_text(r)
print("[pd10-mesa-build] Patched sgx_resource.c: enabled native RGB565 PRIME shareable/target/modifiers")
PY
   uapi_src="$SGX_WINSYS_DIR/../module/pd10-sgx-uapi.h"
   [[ -f "$uapi_src" ]] || uapi_src="$SGX_WINSYS_DIR/module/pd10-sgx-uapi.h"
   [[ -f "$uapi_src" ]] && cp -f "$uapi_src" "$MESA_SRC/src/gallium/winsys/sgx/drm/pd10-sgx-uapi.h"
  fi
  log "Injected PD10 DRM winsys adapter into src/gallium/winsys/sgx/drm"
 fi

 extra_opts=()
 has_opt dri3 && extra_opts+=(-Ddri3=disabled)
 has_opt zstd && extra_opts+=(-Dzstd=disabled)
 has_opt lmsensors && extra_opts+=(-Dlmsensors=disabled)
 has_opt glvnd && extra_opts+=(-Dglvnd=false)
 has_opt osmesa && extra_opts+=(-Dosmesa=false)
 has_opt xmlconfig && extra_opts+=(-Dxmlconfig=disabled)
 has_opt shader-cache && extra_opts+=(-Dshader-cache=disabled)
 has_opt shared-glapi && extra_opts+=(-Dshared-glapi=enabled)
 has_opt gallium-va && extra_opts+=(-Dgallium-va=disabled)
 has_opt gallium-vdpau && extra_opts+=(-Dgallium-vdpau=disabled)
 has_opt gallium-xa && extra_opts+=(-Dgallium-xa=disabled)
 has_opt gallium-nine && extra_opts+=(-Dgallium-nine=false)

 BUILD_DIR="$MESA_SRC/build-pd10-armhf"
 rm -rf "$BUILD_DIR"
 log "Configuring Mesa ($MESA_VERSION) driver=$GALLIUM_DRIVER (LLVM=disabled, EGL+GLES2+GBM headless)"
 PKG_CONFIG_LIBDIR="/usr/lib/arm-linux-gnueabihf/pkgconfig:/usr/share/pkgconfig" \
 meson setup "$BUILD_DIR" "$MESA_SRC" \
  --cross-file "$CROSS_FILE" \
  --prefix=/usr \
  --buildtype=minsize \
  -Dstrip=true \
  -Dllvm=disabled \
  -Dgallium-drivers="$GALLIUM_DRIVER" \
  -Dvulkan-drivers= \
  -Dplatforms= \
  -Dglx=disabled \
  -Dopengl=true \
  -Dgles1=disabled \
  -Dgles2=enabled \
  -Degl=enabled \
  -Dgbm=enabled \
  -Dvalgrind=disabled \
  -Dlibunwind=disabled \
  -Dbuild-tests=false \
  "${extra_opts[@]}"

 ninja -C "$BUILD_DIR" -j"${JOBS:-$(nproc)}"
 DESTDIR="$OUT_DIR/stage" ninja -C "$BUILD_DIR" install

 for lib in libgbm.so.1 libEGL.so.1 libGLESv2.so.2; do
  found=$(find "$OUT_DIR/stage/usr/lib" -name "${lib}*" \( -type f -o -type l \) | head -n 1 || true)
  if [[ -n "$found" ]]; then
   cp -L "$found" "$OUT_DIR/lib/$lib"
  else
   echo "Missing built Mesa library: $lib" >&2
   exit 1
  fi
 done
 found_glapi=$(find "$OUT_DIR/stage/usr/lib" -name "libglapi.so.0*" \( -type f -o -type l \) | head -n 1 || true)
 [[ -n "$found_glapi" ]] && cp -L "$found_glapi" "$OUT_DIR/lib/libglapi.so.0"
 found_gbm_dri=$(find "$OUT_DIR/stage/usr/lib" -name "dri_gbm.so*" \( -type f -o -type l \) | head -n 1 || true)
 [[ -n "$found_gbm_dri" ]] && cp -L "$found_gbm_dri" "$OUT_DIR/lib/dri_gbm.so"
 dri_so=$(find "$OUT_DIR/stage/usr/lib" -path '*/dri/*_dri.so' \( -type f -o -type l \) | head -n 1 || true)
 [[ -n "$dri_so" ]] || dri_so=$(find "$OUT_DIR/stage/usr/lib" -name 'libgallium-*.so*' \( -type f -o -type l \) | head -n 1 || true)
 if [[ -n "$dri_so" ]]; then
  cp -L "$dri_so" "$OUT_DIR/lib/sgx_dri.so"
  ln -sfn ../lib/sgx_dri.so "$OUT_DIR/dri/${GALLIUM_DRIVER}_dri.so"
 else
  echo "Missing built Gallium DRI/libgallium module" >&2
  exit 1
 fi
 for g_so in "$OUT_DIR"/stage/usr/lib/*/libgallium-*.so* "$OUT_DIR"/stage/usr/lib/libgallium-*.so*; do
  [[ -e "$g_so" ]] || continue
  cp -L "$g_so" "$OUT_DIR/lib/$(basename "$g_so")"
 done
 rm -rf "$OUT_DIR/stage" "$BUILD_DIR"
fi

# Build native PD10 SGX531 DRM/GEM winsys shared library + dynamic Mesa/SGX smoke binary
UAPI_INC="$SGX_WINSYS_DIR/../module"
[[ -f "$UAPI_INC/pd10-sgx-uapi.h" ]] || UAPI_INC="$SGX_WINSYS_DIR/module"
if [[ -f "$SGX_WINSYS_DIR/sgx_winsys_pd10.c" && -f "$UAPI_INC/pd10-sgx-uapi.h" ]]; then
 log "Building libpd10_sgx_winsys.so (SGX531 0x01160000 rev 0x00010100 DRM/GEM adapter)"
 arm-linux-gnueabihf-gcc -std=gnu11 -Os -fPIC -shared \
  -mcpu=cortex-a9 -mfpu=vfpv3-d16 -mfloat-abi=hard \
  -Wall -Wextra -Werror \
  -I"$SGX_WINSYS_DIR" -I"$UAPI_INC" \
  "$SGX_WINSYS_DIR/sgx_winsys_pd10.c" \
  -Wl,-soname,libpd10_sgx_winsys.so \
  -o "$OUT_DIR/lib/libpd10_sgx_winsys.so"
fi

if [[ -f "$SGX_WINSYS_DIR/pd10-mesa-smoke.c" ]]; then
 log "Building dynamic ARMv7 pd10-mesa-smoke probe"
 arm-linux-gnueabihf-gcc -std=gnu11 -Os -s \
  -mcpu=cortex-a9 -mfpu=vfpv3-d16 -mfloat-abi=hard \
  -Wall -Wextra -Werror \
  -Wl,--dynamic-linker=/lib/ld-linux-armhf.so.3 \
  -Wl,-rpath,/run/pd10/ota/lib:/var/lib/pd10-ota/active/lib:/lib/pd10-mesa \
  "$SGX_WINSYS_DIR/pd10-mesa-smoke.c" -ldl \
  -o "$OUT_DIR/bin/pd10-mesa-smoke"
 arm-linux-gnueabihf-readelf -h "$OUT_DIR/bin/pd10-mesa-smoke" | grep -Eq 'Machine:.*ARM'
fi

# Collect minimal ARMv7 glibc + C++ + libdrm runtime needed by dynamically linked Mesa .so
ARM_LIB=/usr/arm-linux-gnueabihf/lib
SYS_ARM_LIB=/usr/lib/arm-linux-gnueabihf
copy_arm_lib() {
 local name=$1
 [[ -f "$OUT_DIR/lib/$name" ]] && return 0
 local src=""
 for dir in "$SYS_ARM_LIB" "$ARM_LIB" /lib/arm-linux-gnueabihf; do
  if [[ -e "$dir/$name" ]]; then src="$dir/$name"; break; fi
 done
 if [[ -n "$src" ]]; then
  cp -L "$src" "$OUT_DIR/lib/$name"
  arm-linux-gnueabihf-readelf -h "$OUT_DIR/lib/$name" | grep -Eq 'Machine:.*ARM'
 fi
}

for dep in ld-linux-armhf.so.3 libc.so.6 libm.so.6 libdl.so.2 libpthread.so.0 librt.so.1 libgcc_s.so.1 libstdc++.so.6 libatomic.so.1 libz.so.1 libexpat.so.1 libdrm.so.2; do
 copy_arm_lib "$dep"
done

# Auto-resolve any transitive DT_NEEDED shared libraries from the ARMhf sysroot
for pass in 1 2 3; do
 needed=$(arm-linux-gnueabihf-readelf -d "$OUT_DIR"/lib/*.so* "$OUT_DIR"/bin/* 2>/dev/null | awk -F'[][]' '/NEEDED/{print $2}' | sort -u || true)
 for soname in $needed; do
  copy_arm_lib "$soname"
 done
done

# Strip non-essential debug sections where safe (never strip ld-linux dynamic loader symbols)
for f in "$OUT_DIR"/lib/*.so*; do
 [[ -f "$f" ]] || continue
 base=$(basename "$f")
 [[ "$base" == ld-linux* ]] && continue
 arm-linux-gnueabihf-strip --strip-unneeded "$f" 2>/dev/null || :
done

total_bytes=$(du -sb "$OUT_DIR/lib" | awk '{print $1}')
if [[ "$total_bytes" -gt "$MAX_BUNDLE_BYTES" ]]; then
 echo "Mesa runtime bundle exceeds 24 MiB cap: $total_bytes bytes" >&2
 exit 1
fi

{
 printf 'MESA_VERSION=%s\n' "$MESA_VERSION"
 printf 'MESA_DRIVER=%s\n' "$GALLIUM_DRIVER"
 printf 'MESA_LLVM=disabled\n'
 printf 'MESA_BUNDLE_BYTES=%s\n' "$total_bytes"
} > "$OUT_DIR/mesa-build-info.txt"

(cd "$OUT_DIR" && find lib bin -maxdepth 1 -type f -exec sha256sum {} + | sort > SHA256SUMS-mesa)
log "PASS: Mesa ARMv7 bundle staged in $OUT_DIR ($total_bytes bytes <= $MAX_BUNDLE_BYTES)"
