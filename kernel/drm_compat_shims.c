// SPDX-License-Identifier: GPL-2.0
#include <linux/export.h>
#include <linux/types.h>
#include <video/nomodeset.h>

bool video_firmware_drivers_only(void)
{
	return false;
}
EXPORT_SYMBOL(video_firmware_drivers_only);
