# v4l2_codec2 prebuilt override (S108)

`v4l2_codec2/libv4l2_codec2_{common,components,v4l2}.so` are the known-good
Iris VPU5 Codec2 libraries from the S102-final v6 vendor backup
(`q3in:~/nabu-ack73/backups/20261226-174532/vendor_a.img`). They include:

- the S59/S60 working-tree fixes: `VideoFramePool` GRALLOC dmabuf-id fallback,
  `EncodeInterface` `C2MemoryUsage::CPU_READ` usage and `V4L2Encoder` first-frame
  queue order;
- the S73/S75 source patches (`codec2-v2.patch`, `codec2.patch`), which a plain
  full build of the current shared tree does not apply automatically.

The stock `android.hardware.media.c2-service-v4l2` binary is identical between
S102 and S107 (`8b76ba119c554409…`), and the three prebuilt libraries have the
same SONAME, `DT_NEEDED` list and exported symbols as the S107 build; only the
fix implementations differ.

They are installed under unique module names as
`/vendor/lib64/libv4l2_codec2_{common,components,v4l2}_nabu.so`;
`init.nabu-ack73.rc` bind-mounts all three over the stock
`/vendor/lib64/libv4l2_codec2_*.so` paths in `on post-fs`, before the Codec2
service starts. `file_contexts` labels both stock and `_nabu` files
`same_process_hal_file`; the existing `allow init same_process_hal_file:file
mounton` rule covers the mounts.

Verify the tracked binaries with:

```sh
(cd v4l2_codec2 && sha256sum -c SHA256SUMS)
```

The prebuilt binaries above are authoritative; shared-tree patch archives are
no longer kept. If a codec issue requires a source fix, rebuild the three
libraries from a clean `external/v4l2_codec2` checkout, replace these prebuilts
and update `SHA256SUMS`. Historical codec2/kernel references remain under
`iris-s73/` and `iris-s75/`.

## S110 A18: Codec2 boot-init log classification (no runtime change)

The three Codec2-related boot log observations with the S108 override were
traced in AOSP source on 2026-12-26 and are upstream non-fault diagnostics; no
device-tree override was added.

- `Codec2-FilterWrapper: plugin not OK: -19` (only from the
  `android.hardware.media.c2-service-v4l2` process):
  `ComponentStore::GetFilterWrapper()` passes the optional
  `libc2filterplugin.so` to `DefaultFilterPlugin`, whose `dlopen()` fails
  because no module builds/installs that library on this product (the AOSP
  sample plugin is named `sample-codec2-hidl-plugin`). `mInit` remains
  `NO_INIT` (`-ENODEV`, -19); `FilterWrapper` logs the error and disables
  optional filter wrapping. The service still registers
  `IComponentStore/default`, and Codec2 decode/encode is unaffected. This is
  not a missing runtime dependency.
- `Codec2-ComponentInterface: We have a failed config` (9 boot lines, all from
  pid `mediaswcodec`): each line is from a `c2.android.vorbis.decoder`
  session (clients `system_server`/`systemui`) right after
  `CCodecBufferChannel ... Configured output block pool ids ... => OK`.
  `CCodecBufferChannel` then probes `C2StreamUsageTuning::output{0u,
  C2MemoryUsage::CPU_READ}` for non-surface output; `SimpleC2Interface` audio
  decoders do not define that tuning, so `config_vb()` returns
  `C2_BAD_INDEX`. The caller intentionally ignores `C2_BAD_INDEX`, while the
  AIDL `CompIntf::config()` logs every failed `config_vb()` as an error. It is
  unrelated to `c2-service-v4l2` and does not affect vorbis decode.
- `libminijail ... compile_file: <fd>(75): syscall munmap redefined here`
  (with `<fd>(39): previous definition here`):
  `SetUpMinijail()` concatenates
  `/vendor/etc/seccomp_policy/android.hardware.media.c2-default-seccomp_policy`
  (upstream AOSP `android.hardware.media.c2-default-arm64.policy`) and
  `android.hardware.media.c2-extended-seccomp_policy` into a pipe, so minijail
  cannot resolve `/proc/self/fd/4` (hence `<fd>`). The upstream base policy
  itself defines `munmap: 1` at lines 39 and 75; the device-tree extended
  policy defines 9 unique syscalls with no `munmap` and no overlap with the
  base. `mediaextractor`/`mediaswcodec` duplicate warnings come from APEX
  `crash_dump*.policy` `@include` overlaps and are not changeable from the
  device tree. Minijail is built with `-DALLOW_DUPLICATE_SYSCALLS`; the
  duplicate is a compiler warning only and does not change the allowed set.
  The extended policy stays duplicate-free; the upstream base policy is not
  forked/overridden (removing two v4l2 W lines would not remove the APEX
  warnings and would require overriding a security-policy file).
