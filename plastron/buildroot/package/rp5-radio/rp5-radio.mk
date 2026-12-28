################################################################################
#
# rp5-radio: the Retroid Pocket 5's Wi-Fi driver and firmware, from
# scripts/build-rp5-kernel.sh
#
################################################################################

RP5_RADIO_VERSION = local
RP5_RADIO_SITE = /work/rp5-kernel/radio
RP5_RADIO_SITE_METHOD = local
RP5_RADIO_LICENSE = GPL-2.0 (driver), LicenseRef-LICENSE.QualcommAtheros-ath10k (firmware)
RP5_RADIO_LICENSE_FILES = LICENSE.QualcommAtheros-ath10k Notice.txt
# Built from the kernel's source, which plastron names (THIRD-PARTY.md):
# legal-info points there rather than packing the built modules
RP5_RADIO_REDISTRIBUTE = NO

define RP5_RADIO_INSTALL_TARGET_CMDS
	$(foreach m,pci-pwrctrl-pwrseq.ko ath11k.ko ath11k_pci.ko,
		$(INSTALL) -D -m 0644 $(@D)/$(m) $(TARGET_DIR)/usr/lib/rp5/$(m))
	$(foreach f,amss.bin board-2.bin m3.bin Notice.txt,
		$(INSTALL) -D -m 0644 $(@D)/$(f) $(TARGET_DIR)/lib/firmware/ath11k/QCA6390/hw2.0/$(f))
endef

$(eval $(generic-package))
