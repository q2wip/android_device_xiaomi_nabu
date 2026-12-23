//
// Copyright (C) 2024 Harshit Jain <dev-harsh1998@hotmail.com>
//
// SPDX-License-Identifier: Apache-2.0
//
use super::sysfs::SysFSManager;
use super::err_mgr::mng_err;

// This switch controls the internal MCU. It cannot detect pogo attachment.
const ENABLE: &str = "/sys/devices/platform/xiaomi_keyboard/xiaomi_keyboard_enabled";

pub fn set_keyboard(enable: bool) -> Result<(), bool> {
    SysFSManager::write_to_sysfs(ENABLE, if enable { "1" } else { "0" })
        .map_err(|e| { mng_err(e, ENABLE); false })
}

pub fn get_keyboard() -> Result<bool, bool> {
    SysFSManager::read_from_sysfs(ENABLE)
        .map(|value| value.trim() == "1")
        .map_err(|e| { mng_err(e, ENABLE); false })
}
