#
# Copyright (C) 2021 Jianhui Zhao <zhaojh329@gmail.com>
#
# This is free software, licensed under the GNU General Public License v2.
# See /LICENSE for more information.
#

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

ifeq ($(CONFIG_OVPN_IN_TREE),y)
PKG_NAME:=ovpn
PKG_RELEASE:=1
else
PKG_NAME:=ovpn-backports
PKG_VERSION:=7.0.0.2026032400
PKG_CONFIG_DEPENDS+=CONFIG_TARGET_airoha_an7583 CONFIG_LINUX_5_4 CONFIG_TARGET_mediatek_mt798x CONFIG_LINUX_6_6
ifeq ($(or $(CONFIG_TARGET_airoha_an7581),$(CONFIG_TARGET_airoha_an7583))$(CONFIG_LINUX_5_4),yy)
  AN7581_OVPN_PATCHES:=./patches-an7581-5.4
  PKG_RELEASE:=$(if $(CONFIG_TARGET_airoha_an7583),9,8)
else ifeq ($(CONFIG_TARGET_mediatek_mt798x)$(CONFIG_LINUX_6_6),yy)
  MT798X_OVPN_PATCHES:=./patches-mt798x-6.6
  PKG_RELEASE:=10
else
  PKG_RELEASE:=7
endif

PKG_SOURCE:=$(PKG_NAME)-$(PKG_VERSION).tar.gz
PKG_SOURCE_URL= \
	https://build.openvpn.net/downloads/releases \
	https://swupdate.openvpn.net/community/releases
PKG_HASH:=509ca84cf2bb7b9300b282c11869fc1607b09339b562087e535d070d4c0d26a8
PKG_BUILD_PARALLEL:=1
endif

PKG_MAINTAINER:=Jianhui Zhao <zhaojh329@gmail.com>
PKG_LICENSE:=GPL-2.0-only

include $(INCLUDE_DIR)/package.mk

ifneq ($(MT798X_OVPN_PATCHES),)
  define Build/Patch
	$(call Build/Patch/Default)
	$(call PatchDir,$(PKG_BUILD_DIR),$(MT798X_OVPN_PATCHES),mt798x-6.6/)
  endef
endif

ifneq ($(AN7581_OVPN_PATCHES),)
  define Build/Patch
	$(call Build/Patch/Default)
	$(call PatchDir,$(PKG_BUILD_DIR),$(AN7581_OVPN_PATCHES),an7581-5.4/)
	$(if $(CONFIG_TARGET_airoha_an7583),$(call PatchDir,$(PKG_BUILD_DIR),./patches-an7583-5.4,an7583-5.4/))
  endef
endif

OVPN_DEPENDS:=+kmod-udptunnel4 +IPV6:kmod-udptunnel6 \
	+kmod-crypto-gcm +kmod-crypto-chacha20poly1305

define KernelPackage/ovpn
  SUBMENU:=Network Support
  TITLE:=OpenVPN data channel offload
  DEPENDS:=@OVPN_IN_TREE $(OVPN_DEPENDS)
  KCONFIG:=CONFIG_OVPN
  FILES:=$(LINUX_DIR)/drivers/net/ovpn/ovpn.ko
  AUTOLOAD:=$(if $(filter m,$(CONFIG_OVPN)),$(call AutoLoad,30,ovpn))
endef

define KernelPackage/ovpn/config
	# Linux 6.16 introduced the in-tree ovpn driver.
	config OVPN_IN_TREE
		bool
		default n if LINUX_4_4 || LINUX_4_14 || LINUX_4_19
		default n if LINUX_5_4 || LINUX_5_10 || LINUX_5_15
		default n if LINUX_6_1 || LINUX_6_6 || LINUX_6_12
		default y
endef

define KernelPackage/ovpn-backports
  SUBMENU:=Network Support
  TITLE:=OpenVPN data channel offload (backport)
  DEPENDS:=@!OVPN_IN_TREE $(OVPN_DEPENDS) \
	+TARGET_airoha_an7581:kmod-crypto-hw-airoha-eip93 \
	+kmod-crypto-lib-chacha20 +kmod-crypto-lib-poly1305
  # Note: TCP requires STREAM_PARSER but it can't be selected by out-of-tree
  # modules, so pull in AF_KCM for now. This needs to be patched on kernel
  # side.
  #KCONFIG:=CONFIG_STREAM_PARSER=y
  KCONFIG:=CONFIG_AF_KCM
  FILES:=$(PKG_BUILD_DIR)/drivers/net/ovpn/ovpn.ko
  AUTOLOAD:=$(call AutoLoad,30,ovpn)
endef

define KernelPackage/ovpn/description
  This module enhances the performance of the OpenVPN userspace software
  by offloading the data channel processing to kernelspace.
endef

KernelPackage/ovpn-backports/description = $(KernelPackage/ovpn/description)

ifeq ($(CONFIG_OVPN_IN_TREE),y)
# The kernel build supplies ovpn, either built in or as a module.
define Build/Prepare
	mkdir -p $(PKG_BUILD_DIR)
endef

define Build/Compile
endef
else
NOSTDINC_FLAGS += \
	$(KERNEL_NOSTDINC_FLAGS) \
	-I$(PKG_BUILD_DIR)/include \
	-I$(PKG_BUILD_DIR)/compat-include \
	-include $(PKG_BUILD_DIR)/linux-compat.h \
	-DOVPN_MODULE_VERSION=\\\"$(PKG_VERSION)-openwrt-$(PKG_RELEASE)\\\"

EXTRA_KCONFIG:= \
	CONFIG_OVPN=m

PKG_EXTMOD_SUBDIRS = drivers/net/ovpn

MAKE_OPTS:= \
	M="$(PKG_BUILD_DIR)/$(PKG_EXTMOD_SUBDIRS)" \
	NOSTDINC_FLAGS="$(NOSTDINC_FLAGS)" \
	$(EXTRA_KCONFIG)

define Build/Compile
	+$(KERNEL_MAKE) $(PKG_JOBS) \
		$(MAKE_OPTS) \
		modules
endef
endif

$(eval $(call KernelPackage,ovpn-backports))

# Metadata scans see both packages. Only the backport uses the release tarball.
ifdef DUMP
  PKG_SOURCE:=
  PKG_VERSION:=
  PKG_RELEASE:=1
endif
$(eval $(call KernelPackage,ovpn))
