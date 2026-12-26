# FastRPC libcdsprpc override (S101)

`libcdsprpc_nabu` is a vendor prebuilt module that installs as
`/vendor/lib64/libcdsprpc.so` and overrides the stock xiaomi prebuilt
`libcdsprpc` module (which uses the downstream 4.14 `/dev/cdsprpc-smd`
UAPI). It is built from `qualcomm/fastrpc` (development
`cee3789f0dad7238908acf3c6fded7d17a71ba6a`) for the mainline
`/dev/fastrpc-cdsp` + `/dev/dma_heap/system` UAPI.

The binary `fastrpc/libcdsprpc.so` is not tracked in git. Stage it with:

```sh
reports/bringup/runtime/S7/S101-npu-reuse/device/fastrpc/stage-fastrpc-lib.sh \
    --dst /path/to/device/xiaomi/nabu_ack73 \
    --src /tmp/s101-fastrpc/out/libcdsprpc.so
```

`device.mk` adds `libcdsprpc_nabu` to `PRODUCT_PACKAGES`;
`nabu-vendor-ack73.mk` no longer lists the stock `libcdsprpc`. Other vendor
blobs that declare `shared_libs: ["libcdsprpc"]` (libhta, HVX/SNPE) are
resolved to the new file because it has the same SONAME and install path.

## S102-A11 production build (2026-12-26)

The S102-final v6 vendor image ships the restricted-export stripped build
(457,928 B, SHA-256 `2de10c73a2952b3f75f2a56e802c7f0597e908c75859e610a6471ee7023b2482`),
built from the same `qualcomm/fastrpc` `v1.0.10` source plus the two patches
archived under `fastrpc/patches/`:

- `0001-fastrpc-dmabuf-sync.patch` — flush/invalidate DMA-BUF arguments around
  `remote_handle_invoke_domain` (required on non-coherent CDSP SMMU).
- `0002-rpcmem-init-refcount.patch` — reference-count `rpcmem_init/deinit` so
  repeated init/deinit from multiple libraries does not close shared fds.

`libcdsprpc.so` remains intentionally untracked; stage the production binary
at `fastrpc/libcdsprpc.so` before building.
