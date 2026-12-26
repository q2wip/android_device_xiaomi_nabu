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

Source-level rebuild material remains archived in
`patches/shared-trees/external-v4l2_codec2-s73-s75.patch` and `iris-s73/`,
`iris-s75/`; if a codec issue requires a source fix, rebuild the three
libraries from that patch, replace these prebuilts and update `SHA256SUMS`.
