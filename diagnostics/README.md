# nabu_ack73 module-loader diagnostics

This directory contains offline tests, diagnostic collection helpers, and the
independent patches needed to wire the `modules/` loader changes into shared
files **without modifying those shared files in the modules change itself**.

## Files changed/added in the variant tree

- `modules/init.insmod.sh` — rewritten loader:
  - keeps the original `init.insmod.cfg` `action|arg` format and `modprobe`
    expansion (`*`, `-b *`, explicit module names);
  - logs every action start/end, return code, elapsed time, failures and a final
    summary to stdout/stderr;
  - wraps `modprobe`/`insmod` in `timeout -k 5 <N>` (default 45 s, override with
    `INIT_INSMOD_MODPROBE_TIMEOUT` for tests);
  - adds `state|<prefix>` config directive owning `<prefix>.status`,
    `<prefix>.ready`, `<prefix>.done`, `<prefix>.errors`;
  - sets `ready=1` **only** when every entry returned 0; on failure/timeout
    `ready=0`, `status=failed|timeout`, `done=1`;
  - if a watchdog already marked `status=timeout`, late completion preserves
    `status=timeout ready=0 done=1` and exits 124 instead of flipping ready.
- `modules/init.insmod.watch.sh` — new tiny bounded-wait backstop. It polls
  `<prefix>.done` for `<timeout-seconds>`, then sets `status=timeout ready=0
  done=1` and exits 124. It never sets ready=1.
- `modules/init.insmod.qcom.cfg` — uses `state|vendor.all.modules`; removes the
  old unconditional `setprop|vendor.all.modules.ready` line (that line was the
  source of false-ready).
- `modules/init.insmod.touch.cfg` — uses separate
  `state|vendor.nabu.touch.modules` namespace so late touch loading cannot
  modify the boot-time `vendor.all.modules.*` result.
- `modules/Android.bp` — builds `init.insmod.watch.sh` as a vendor sh_binary.
- `diagnostics/` — this directory (not packaged into the image).

## Property semantics

| Property | Values | Meaning |
|---|---|---|
| `vendor.all.modules.status` | `running`, `ok`, `failed`, `timeout` | terminal result of the primary loader |
| `vendor.all.modules.ready` | `0`/`1` | `1` only after all cfg entries succeeded |
| `vendor.all.modules.done` | `0`/`1` | `1` on every terminal state including failure/timeout |
| `vendor.all.modules.errors` | decimal | failed entry count (includes timeouts) |
| `vendor.nabu.touch.modules.*` | same | separate late-touch loader state |

## Wiring patches (shared files are not modified here)

Apply these independently, or mirror them if the shared files are already being
edited by another bring-up task:

- `patches/init.nabu-ack73.rc.patch`
  - adds `stdio_to_kmsg` to `insmod_sh` and `insmod_touch_sh`;
  - adds `insmod_watchdog` service running
    `/vendor/bin/init.insmod.watch.sh vendor.all.modules 60` with
    `stdio_to_kmsg`;
  - keeps `on early-init` loading (now also initializes `status/errors/done` and
    starts the watchdog);
  - changes `on post-fs-data` from `wait_for_prop vendor.all.modules.ready 1`
    to `wait_for_prop vendor.all.modules.done 1`.
  - `on boot` USB configfs/adb setup and touch triggers are unchanged. Because
    `done=1` is produced on success, failure, per-call timeout, and watchdog
    timeout, boot proceeds to USB/adbd in all branches, while `ready` remains
    truthful.
- `patches/sepolicy.patch`
  - `sepolicy/vendor/property.te`: new `vendor_all_modules_status_prop` and
    `vendor_nabu_touch_modules_prop` types plus `vendor_init` set_prop;
  - `sepolicy/vendor/property_contexts`: maps
    `vendor.all.modules.{status,done,errors}` and `vendor.nabu.touch.modules.`;
  - `sepolicy/vendor/file_contexts`: labels
    `/vendor/bin/init.insmod.watch.sh` as `init_insmod_sh_exec`;
  - `sepolicy/vendor/init_insmod_sh.te`: read/write state properties, shell
    read access for diagnostics, and `kmsg_debug_device` write for
    `stdio_to_kmsg` output.
- `patches/device.mk.patch`
  - adds `init.insmod.watch.sh` to `PRODUCT_PACKAGES`.

**All three patches are required for full behavior.** If the watchdog package
or service is missing, the loader still sets `done=1` on all normal
success/failure/per-modprobe-timeout paths; the external watchdog is the
backstop for a loader that never reaches completion (missing/killed/blocked
before any bound) and is what makes the post-fs-data wait bounded in that case.
Do not change the rc to wait on `vendor.all.modules.ready`, or failure/timeout
will again block boot before USB.

## Offline simulation

No Android build and no device access required:

```sh
sh diagnostics/tests/run-tests.sh
```

The test harness mocks `modprobe`, `insmod`, `setprop`, and `getprop` in a
temporary directory and exercises:

- success (`status=ok ready=1 done=1`, logs and modprobe expansion);
- `modprobe` failure (`status=failed ready=0 done=1 errors=1`, never sets
  `ready=1`);
- per-command timeout (`status=timeout ready=0 done=1`, exits 124 and completes
  bounded by the timeout);
- watchdog timeout (`status=timeout ready=0 done=1`, exits 124);
- watchdog early completion (leaves `ok/ready=1` untouched, exits immediately);
- loader finishing after watchdog timeout (preserves `timeout/ready=0`);
- touch cfg failure in its own namespace while `vendor.all.modules.*` stays
  untouched;
- missing `modules.load` and `insmod` failure paths.

## On-device diagnostic collection (future use)

`collect-module-diag.sh` is a read-only helper to run once the device is booted
(e.g. via `adb shell sh /data/local/tmp/collect-module-diag.sh`). It prints
module-loader properties, service/USB state, relevant `dmesg` lines, loaded
module counts, and best-effort pstore console tails. It is not packaged and was
not run against a device.
