# SPDX-License-Identifier: GPL-3.0-only
#
# Copyright (C) 2021 ImmortalWrt.org

include $(TOPDIR)/rules.mk

PKG_NAME:=uugamebooster
ifeq ($(ARCH),aarch64)
  PKG_VERSION:=14.14.4
  PKG_RELEASE:=1
  PKG_SOURCE:=$(PKG_NAME)-$(PKG_VERSION)-h3c-nx30pro.tar.gz
  PKG_SOURCE_URL:=https://uurouter.gdl.netease.com/uuplugin/h3c-nx30pro/v$(PKG_VERSION)/uu.tar.gz?
  PKG_HASH:=3b6093a98e5efb3524a08ab8310dff74f13e220f6ee470afdf3cdd0180a91883
else
  PKG_VERSION:=14.6.24
  PKG_RELEASE:=2
  PKG_SOURCE:=$(PKG_NAME)-$(PKG_VERSION)-$(ARCH).tar.gz
  PKG_SOURCE_URL:=https://uurouter.gdl.netease.com/uuplugin/openwrt-$(ARCH)/v$(PKG_VERSION)/uu.tar.gz?
endif

ifeq ($(ARCH),arm)
  PKG_HASH:=43ee73e373c33252f9fd0a96fc911badc265afecd5a832bc0dffad7522ea2063
else ifeq ($(ARCH),mipsel)
  PKG_HASH:=e604867d42eed57e4c288f9c20107f4baada158a9c3ee8226a914469f7f9c171
else ifeq ($(ARCH),x86_64)
  PKG_HASH:=d75a2934071b3624774c04fd3037bf46153b2ff5a9088017d00ffe86c4c9a951
endif

PKG_LICENSE:=Proprietary

include $(INCLUDE_DIR)/package.mk

STRIP:=true

TAR_CMD=$(HOST_TAR) -C $(1)/ $(TAR_OPTIONS)

define Package/uugamebooster
  SECTION:=net
  CATEGORY:=Network
  DEPENDS:=@(aarch64||arm||mipsel||x86_64) +kmod-tun +aarch64:libstdcpp +aarch64:libgcc
  TITLE:=NetEase UU Game Booster
  URL:=https://uu.163.com
endef

define Package/uugamebooster/description
  NetEase's UU Game Booster Accelerates Triple-A Gameplay and Market.
endef

ifeq ($(ARCH),aarch64)
  # The H3C archive omits the nftables helper used by UU.
  define Download/xtables
    FILE:=uugamebooster-14.6.24-aarch64.tar.gz
    URL:=https://uurouter.gdl.netease.com/uuplugin/openwrt-aarch64/v14.6.24/uu.tar.gz?
    HASH:=6db33c00d3c90a61b9f4561329295b4cebd5f4a4a09bed94a3d64b850ca653d3
  endef
  $(eval $(call Download,xtables))

  define Build/Prepare
	$(call Build/Prepare/Default)
	$(HOST_TAR) -C $(PKG_BUILD_DIR) -xzf $(DL_DIR)/uugamebooster-14.6.24-aarch64.tar.gz xtables-nft-multi
  endef
endif

define Build/Compile
endef

define Package/uugamebooster/conffiles
/.uuplugin_uuid
/usr/share/uugamebooster/uu.conf
endef

define Package/uugamebooster/install
	$(INSTALL_DIR) $(1)/usr/bin $(1)/usr/share/uugamebooster
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/uuplugin $(1)/usr/bin/uugamebooster
ifeq ($(ARCH),aarch64)
	$(INSTALL_DATA) $(CURDIR)/files/h3c.sh $(1)/usr/share/uugamebooster/
endif
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/xtables-nft-multi $(1)/usr/bin/xtables-nft-multi
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/xuplugin-guardian $(1)/usr/bin/xuplugin-guardian

	$(INSTALL_CONF) $(PKG_BUILD_DIR)/uu.conf $(1)/usr/share/uugamebooster/uu.conf

	$(INSTALL_DIR) $(1)/etc/config $(1)/etc/init.d
	$(INSTALL_CONF) $(CURDIR)/files/uugamebooster.config $(1)/etc/config/uugamebooster
	$(INSTALL_BIN) $(CURDIR)/files/uugamebooster.init $(1)/etc/init.d/uugamebooster
endef

$(eval $(call BuildPackage,uugamebooster))
