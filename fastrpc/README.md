# FastRPC libcdsprpc override (S101)

`libcdsprpc_nabu` is a vendor prebuilt module that installs as
`/vendor/lib64/libcdsprpc_nabu.so`; init bind-mounts it over the stock
`/vendor/lib64/libcdsprpc.so` in `on post-fs` before vendor services load
it. This avoids Soong duplicate output rules against the stock xiaomi
prebuilt `libcdsprpc` module (which uses the downstream 4.14
`/dev/cdsprpc-smd` UAPI). It is built from `qualcomm/fastrpc` (development
`cee3789f0dad7238908acf3c6fded7d17a71ba6a`) for the mainline
`/dev/fastrpc-cdsp` + `/dev/dma_heap/system` UAPI.

The production binary `fastrpc/libcdsprpc.so` is tracked in git since S107
(SHA-256 recorded in `fastrpc/SHA256SUMS`). To rebuild it from source, the
historical staging helper can still be used:

```sh
reports/bringup/runtime/S7/S101-npu-reuse/device/fastrpc/stage-fastrpc-lib.sh \
    --dst /path/to/device/xiaomi/nabu_ack73 \
    --src /tmp/s101-fastrpc/out/libcdsprpc.so
```

`device.mk` adds both `libcdsprpc` (stock target file) and `libcdsprpc_nabu`
to `PRODUCT_PACKAGES`; `nabu-vendor-ack73.mk` no longer lists stock
`libcdsprpc`. Other vendor blobs that declare `shared_libs: ["libcdsprpc"]`
(libhta, HVX/SNPE) resolve the bind-mounted file at `/vendor/lib64/libcdsprpc.so`
through the same SONAME.

## S102-A11 production build (2026-12-26)

The S102-final v6 vendor image ships the restricted-export stripped build
(457,928 B, SHA-256 `2de10c73a2952b3f75f2a56e802c7f0597e908c75859e610a6471ee7023b2482`),
built from the same `qualcomm/fastrpc` `v1.0.10` source plus the two patches
archived under `fastrpc/patches/`:

- `0001-fastrpc-dmabuf-sync.patch` — flush/invalidate DMA-BUF arguments around
  `remote_handle_invoke_domain` (required on non-coherent CDSP SMMU).
- `0002-rpcmem-init-refcount.patch` — reference-count `rpcmem_init/deinit` so
  repeated init/deinit from multiple libraries does not close shared fds.

`fastrpc/libcdsprpc.so` is tracked in this repository since S107; verify it
with `(cd fastrpc && sha256sum -c SHA256SUMS)` before building.
