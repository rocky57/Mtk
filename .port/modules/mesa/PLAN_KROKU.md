# PLAN KROKU: mesa (Stage 4B.3 — akceptacja pd10-sgx w sgx_frame.c)

## Obserwacja (`boot-87ffb1e0/mesa-probe.txt`, `b294-d56f6d3`)
- `MESA_LOADER_DRIVER_OVERRIDE=sgx` zadziałało: Mesa ładuje sterownik `sgx`.
- `sgx` odpada w `sgxws_dev_create()` z komunikatem:
  `MESA: error: sgx: no SGX kernel driver on fd 5 (pd10-sgx): -19` (`-ENODEV`).
- `sgxws_powervr_sgx_dev_create()` w `sgx_pd10_backend.c` nie jest jeszcze wywoływane, bo `sgx_frame.c` odrzuca nazwę DRM drivera `"pd10-sgx"` (oczekuje nazwy upstreamowej, np. `"powervr_sgx"`).

## Plan 1 małego kroku
1. W `current/payload/mesa/build-mesa.sh` (zaraz po skopiowaniu `sgx_pd10_backend.c`) załatać `src/gallium/winsys/sgx/drm/sgx_frame.c` krótkim skryptem Pythona: znaleźć miejsce z `"no SGX kernel driver on fd"` / porównaniem nazwy DRM drivera i dopisać obsługę `"pd10-sgx"` tak, aby wywoływało `sgxws_powervr_sgx_dev_create(fd, opts, &dev)`.
