# nabu SSC sensors HAL

Minimal AIDL `android.hardware.sensors` HAL (ISensors v3) for the Xiaomi Pad 5
(nabu) on ACK 7.3 + mainline Linux. It talks directly to the Qualcomm Sensor
Core (SSC) on SLPI over QMI/QRTR (service ID `0x190`), mirroring the protocol
used by the mainline [libssc](https://libssc.dylanvanassche.be) project. No
proprietary `sensors.ssc.so`/`sensors.qti`/`sscrpcd` code is used.

Files:

- `SscWire.{h,cpp}`: minimal QMI + protobuf wire encoder/decoder for the SSC
  control/SUID/attribute/measurement messages.
- `SscClient.{h,cpp}`: QRTR socket, SSC service lookup and async indication
  dispatch.
- `SscSensor.{h,cpp}`: sensor metadata/attributes and event decoding for
  accelerometer, gyroscope, magnetometer, ambient light, proximity,
  orientation (azimuth from the DSP rotation vector) and Xiaomi pickup.
  The optional SLPI `pickup` SUID reports message 1024 with three floats.
  The first value is 1 on lift and 2 on put-down. Publish both through the
  private wake-up/on-change sensor `xiaomi.sensor.pickup` (0x01fa265c).
  Its power metadata is an estimate. crDroid Settings matches value 1.
  With raise-to-wake enabled, check for a screen-off PickupSensor listener
  in sensorservice and a gesture wake tagged PickupSensor after lifting.
- `Sensors.{h,cpp}`: AIDL `ISensors` implementation, discovery and FMQ event
  posting. Startup discovery retries every 1s up to the discovery timeout
  (`vendor.sensors.discovery_timeout_ms`, default 45s) when the QRTR service,
  registry sensor, or sensor SUID list is not ready yet; empty SUID responses
  are not treated as final until at least one sensor exists and the kind has
  stayed empty for three consecutive passes.
- `DiscoveryPolicy.h`: retry/confirmation state for SSC sensor-kind discovery.
- `EventDispatcher.{h,cpp}`: Event/WakeLock FMQ and wake lock handling,
  adapted from the LineageOS mainline Sensors HAL (Apache-2.0).
- `android.hardware.sensors-service.nabu.rc`: init service (`class hal`,
  additionally triggered when `vendor.hexagonrpcd-sdsp` starts);
  `stdio_to_kmsg` also mirrors the HAL's discovery milestone lines into the
  kernel log so they survive logcat main-buffer rollover.
- `android.hardware.sensors.nabu.xml`: VINTF AIDL fragment.
- `ssc_probe.cpp`: `ssc_probe` diagnostics binary installed in `/vendor/bin`
  (queries the SSC directly, prints discovered sensors/attributes and real
  samples for 5 seconds; independent of sensorservice).

Prerequisites supplied by the device tree / init scripts:

- SLPI remoteproc running and `hexagonrpcd` serving the sensor registry/config
  tree from `/data/vendor/hexagonrpcd-root` (see `rootdir/bin/init.nabu.dsp-boot.sh`).
- `hexagonrpcd` must expose `/mnt/vendor/persist/sensors/registry` backed by a
  writable private copy of `/mnt/vendor/persist/sensors/registry`
  (`registry/` subdirectory with per-sensor config files plus
  `sns_reg_version`).
- SELinux permissive currently; for enforcing builds add
  `qipcrtr_socket` permissions for `hal_sensors_default` (already added to
  `sepolicy/vendor/hal_sensors_default.te`).

Debugging:

```
adb logcat -s NabuSensors NabuSsc NabuSscProbe
adb shell dumpsys sensorservice
adb shell service list | grep -i sensors
adb shell ssc_probe
```
