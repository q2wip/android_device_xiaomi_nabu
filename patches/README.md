# Shared-tree patches for three-repo reproduction

These patches live in the device tree because they touch projects outside the
three pinned repositories (`device/xiaomi/nabu_ack73`, `vendor/xiaomi/nabu`,
`kernel/xiaomi/nabu-7.3`) on top of a complete crDroid/A17 source tree.

Apply them only to a clean shared tree; do not re-apply on an already patched
checkout.

## `external-v4l2_codec2-s73-s75.patch`

Baseline: `external/v4l2_codec2` at `6685af1` ("Use the output pixel format
requested by the decoder when available"). Since S108, normal builds use the
tracked prebuilt override under `v4l2_codec2/`; this patch is kept for source
rebuilds when a codec issue requires changing the code. This combines:

- `device/xiaomi/nabu_ack73/iris-s73/codec2-v2.patch` (AIDL bufferpool2
  metadata + Iris NV12 sizing/queue order);
- `device/xiaomi/nabu_ack73/iris-s75/codec2.patch` (AVC bitrate/level caps and
  `EncodeHelpers` mapping);
- the three extra working-tree fixes present on the S102 building host
  (`EncodeInterface` CPU_READ usage, `VideoFramePool` GRALLOC fallback and
  `V4L2Encoder` queue order).

```sh
git -C external/v4l2_codec2 apply \
  /path/to/device/xiaomi/nabu_ack73/patches/shared-trees/external-v4l2_codec2-s73-s75.patch
```

The corresponding `qcom-iris.ko` S73/S75 patches are already committed in the
integrated kernel tree; `iris-s75/iris.patch` is retained only as reference.

## `build-soong-lowmem.patch`

Baseline: `build/soong` at `a30ba97c8`. Limits the Go GC/memory growth of
`soong_build` for 30 GiB build hosts. Apply only if the host needs the
workaround:

```sh
git -C build/soong apply \
  /path/to/device/xiaomi/nabu_ack73/patches/shared-trees/build-soong-lowmem.patch
```
