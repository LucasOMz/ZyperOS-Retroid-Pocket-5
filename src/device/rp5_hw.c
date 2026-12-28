/* SPDX-License-Identifier: GPL-3.0-only */
/* The Retroid Pocket 5's facts for the log pack's hardware report
 * (src/hwreport.h): its panel with the kernel's line about it, its inputs and
 * the kernel's line about the Adreno. It has no closed files that the card
 * brings: its GPU's firmware is linux-firmware's, in the image. */
#include "hwfacts.h"

void plat_hw_facts(hw_facts *f)
{
	static char klog[1 << 18];
	char line[160];

	memset(f, 0, sizeof *f);
	f->closed_total = -1;
	hwf_builtin_panel(f, NULL);
	hwf_common(f);
	hwf_klog(klog, sizeof klog);
	if (hw_klog_line(klog, "ch13726a", line, sizeof line) || hw_klog_line(klog, "panel", line, sizeof line))
		hwf_builtin_panel(f, line);
	if (hw_klog_line(klog, "adreno", line, sizeof line))
		hwf_copy(f->gpu_kernel, sizeof f->gpu_kernel, line);
}
