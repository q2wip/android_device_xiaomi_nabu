# GPU stack for nabu ACK 7.3 (mainline DRM/msm, Adreno A640).
# Inherit at the end of device/xiaomi/nabu_ack73/device.mk after
# device/xiaomi/nabu_ack73/nabu-vendor-ack73.mk so the filter-out below also
# removes stock Adreno entries.

# Mesa Freedreno EGL/GLES (OpenGL ES 3.2) + Turnip Vulkan for mainline DRM.
# These modules are built by gpu/Android.mk from external/mesa3d.
PRODUCT_PACKAGES += \
    libgallium_dri \
    libEGL_mesa \
    libGLESv1_CM_mesa \
    libGLESv2_mesa \
    vulkan.freedreno

# Runtime dependencies of the Mesa loader/driver (vendor variants are already
# present in the vendor image; list them explicitly to keep the dependency
# graph self-contained).
PRODUCT_PACKAGES += \
    libdrm \
    libui

# Mesa 26 Turnip needs glslangValidator >= 12.2 at build time for its BVH
# shaders and float32/float64 SPIR-V headers.  external/deqp-deps/glslang
# provides the host module `glslangValidator`.
PRODUCT_HOST_PACKAGES += glslangValidator

# Stock Adreno / KGSL userspace is unusable with Linux 7.3 mainline DRM and
# must not be packaged alongside Mesa.  Keep this list in sync with the
# removal patch in gpu/shared-conflicts.patch.
_GPU_OLD_ADRENO_PACKAGES := \
    eglSubDriverAndroid \
    libEGL_adreno \
    libGLESv1_CM_adreno \
    libGLESv2_adreno \
    libq3dtools_adreno \
    libq3dtools_esx \
    vulkan.adreno \
    libVkLayer_q3dtools \
    libadreno_app_profiles \
    libadreno_utils \
    libC2D2 \
    libCB \
    libc2d30_bltlib \
    libOpenCL \
    libgsl \
    libllvm-glnext \
    libllvm-qcom
PRODUCT_PACKAGES := $(filter-out $(_GPU_OLD_ADRENO_PACKAGES),$(PRODUCT_PACKAGES))
