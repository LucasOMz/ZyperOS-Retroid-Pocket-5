################################################################################
#
# rp5-jack: the Retroid Pocket 5's sound follows its headphone jack
#
################################################################################

RP5_JACK_VERSION = 1.0
RP5_JACK_SITE = $(BR2_EXTERNAL_PX2_PATH)/package/rp5-jack/src
RP5_JACK_SITE_METHOD = local
RP5_JACK_LICENSE = GPL-3.0+
RP5_JACK_LICENSE_FILES = LICENSE
RP5_JACK_DEPENDENCIES = alsa-lib

define RP5_JACK_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -Wall -Wextra \
		-o $(@D)/rp5-jack $(@D)/rp5-jack.c -lasound
endef

define RP5_JACK_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/rp5-jack $(TARGET_DIR)/usr/sbin/rp5-jack
endef

$(eval $(generic-package))
