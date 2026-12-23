# GPU / DRM configuration for Xiaomi Pad 5 (nabu), ACK 7.3 (Linux 7.3).
# Include from device/xiaomi/nabu_ack73/BoardConfig.mk before
# vendor/xiaomi/nabu/BoardConfigVendor.mk.

# Kernel 7.3 firmware loader searches firmware_class.path (fw_path_para) and
# /lib/firmware only for direct requests.  Keep the stock /vendor/firmware
# layout (a640_gmu.bin, a630_sqe.fw, a640_zap.{mdt,b00,b01,b02,elf}) and point
# the direct search path at it.  This fixes:
#   - request_firmware_direct("a640_zap.mdt")  (DT zap-shader firmware-name)
#   - request_firmware_direct("a640_gmu.bin")  (legacy GMU fallback)
#   - request_firmware_direct("a630_sqe.fw")   (legacy SQE fallback)
#   - mdt_loader segments /vendor/firmware/a640_zap.b00..b02
BOARD_KERNEL_CMDLINE += firmware_class.path=/vendor/firmware

# Mesa 26.1 is built from external/mesa3d with its own Meson build, wrapped by
# gpu/Android.mk.  Build Mesa's Freedreno Gallium (EGL/GLES) for mainline
# DRM/msm and Turnip Vulkan (freedreno-kmds=msm), never the KGSL backend.
BOARD_MESA3D_USES_MESON_BUILD := true
BOARD_MESA3D_GALLIUM_DRIVERS := freedreno
BOARD_MESA3D_VULKAN_DRIVERS := freedreno
BOARD_MESA3D_BUILD_LIBGBM := false
BOARD_MESA3D_MESON_ARGS := \
    -Dfreedreno-kmds=msm \
    -Dglx=disabled \
    -Dgles1=enabled \
    -Dgles2=enabled \
    -Dzlib=enabled \
    -Dzstd=disabled \
    -Dxmlconfig=disabled \
    -Dexpat=disabled \
    -Dperfetto=false \
    -Dandroid-libperfetto=disabled \
    -Dvalgrind=disabled \
    -Dlibunwind=disabled \
    -Dlmsensors=disabled \
    -Ddisplay-info=disabled \
    -Dgallium-va=disabled \
    -Dgallium-rusticl=false \
    -Dbuild-tests=false \
    -Denable-glcpp-tests=false \
    -Dvulkan-beta=false
