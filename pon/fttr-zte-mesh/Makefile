# SPDX-License-Identifier: Apache-2.0
include $(TOPDIR)/rules.mk

PKG_NAME:=fttr-zte-mesh
PKG_VERSION:=0.1.0
PKG_RELEASE:=3
PKG_LICENSE:=Apache-2.0 AND MIT

include $(INCLUDE_DIR)/package.mk

define Package/fttr-zte-mesh
  SECTION:=net
  CATEGORY:=Network
  SUBMENU:=PON
  TITLE:=ZTE Mesh integration for FTTR setup
  DEPENDS:=@aarch64 +openwrt-fttr +zte-mesh +rpcd +rpcd-mod-ucode +ucode +ucode-mod-fs +ucode-mod-uci +ucode-mod-ubus
endef

define Package/fttr-zte-mesh/description
  Bridges ZTE serial and operational BSS evidence to FTTR setup, follows LAN
  Wi-Fi profiles and dispatches batch configuration through ZTE MultiAP.
  Opt-in integration with guarded G1612 bridge recovery on HM2004-DU.
endef

define Build/Prepare
	mkdir -p $(PKG_BUILD_DIR)
	$(CP) ./src/* $(PKG_BUILD_DIR)/
endef

define Build/Configure
endef

define Build/Compile
	$(TARGET_CC) $(TARGET_CFLAGS) -std=c11 -D_DEFAULT_SOURCE -O2 -Wall -Wextra $(TARGET_LDFLAGS) -o $(PKG_BUILD_DIR)/topology $(PKG_BUILD_DIR)/topology.c
	$(TARGET_CC) $(TARGET_CFLAGS) -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra $(TARGET_LDFLAGS) -o $(PKG_BUILD_DIR)/query $(PKG_BUILD_DIR)/query.c
endef

define Package/fttr-zte-mesh/install
	$(INSTALL_DIR) $(1)/usr/libexec/fttr-zte-mesh $(1)/usr/share/rpcd/ucode $(1)/usr/share/ucode/fttr $(1)/etc/init.d $(1)/etc/config
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/topology $(PKG_BUILD_DIR)/query $(1)/usr/libexec/fttr-zte-mesh/
	$(INSTALL_BIN) ./files/follow-root ./files/apply ./files/recover $(1)/usr/libexec/fttr-zte-mesh/
	$(INSTALL_DATA) ./files/query.uc $(1)/usr/libexec/fttr-zte-mesh/
	$(INSTALL_DATA) ./files/zte_mesh.uc ./files/zte_recovery.uc $(1)/usr/share/ucode/fttr/
	$(INSTALL_DATA) ./files/fttr.zte-mesh $(1)/usr/share/rpcd/ucode/
	$(INSTALL_BIN) ./files/fttr-zte-mesh.init $(1)/etc/init.d/fttr-zte-mesh
	$(INSTALL_CONF) ./files/fttr_zte_mesh.config $(1)/etc/config/fttr_zte_mesh
endef

define Package/fttr-zte-mesh/conffiles
/etc/config/fttr_zte_mesh
endef

$(eval $(call BuildPackage,fttr-zte-mesh))
