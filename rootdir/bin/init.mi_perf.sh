#!/vendor/bin/sh
#
# Copyright (C) 2024 Paranoid Android
# SPDX-License-Identifier: Apache-2.0
#

function write_irq_affinity() {
    # Arguments:
    # $1 = irq name
    # $2 = cpu id
    irq_dir="$(dirname /proc/irq/*/$1)"
    [ -d "$irq_dir" ] || return 0
    affinity_list="${irq_dir}/smp_affinity_list"
    # Skip read-only nodes (e.g. chained controllers without irq_set_affinity).
    # Root [ -w ] passes on 0444 procfs files, so guard the write itself too.
    [ -w "$affinity_list" ] || return 0
    { echo $2 > "$affinity_list"; } 2>/dev/null || return 0
}

# IRQ Tuning
# gpu-irq (ex kgsl_3d0_irq) -> CPU 1
# msm-kms (ex msm_drm) -> CPU 2
# NOTE: msm-kms can only stay on CPU0 for now: its msm_mdss chained IRQ
# controller lacks irq_set_affinity (read-only proc node) until kernel support.
write_irq_affinity gpu-irq 1
write_irq_affinity msm-kms 2
