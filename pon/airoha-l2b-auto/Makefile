# SPDX-License-Identifier: MIT
include $(TOPDIR)/rules.mk
PKG_NAME:=airoha-l2b-auto
PKG_VERSION:=0.1.0
PKG_RELEASE:=1
PKG_LICENSE:=MIT
PKGARCH:=all
include $(INCLUDE_DIR)/package.mk
define Package/airoha-l2b-auto
  SECTION:=net
  CATEGORY:=Network
  SUBMENU:=PON
  TITLE:=Automatic AN7581 native L2B VLAN profile selection
  DEPENDS:=+flock +ip-bridge +ip-full
endef
define Package/airoha-l2b-auto/conffiles
/etc/config/airoha_l2b
endef
define Build/Compile
endef
define Package/airoha-l2b-auto/install
	$(INSTALL_DIR) $(1)/usr/sbin $(1)/usr/libexec $(1)/etc/init.d $(1)/etc/config $(1)/etc/hotplug.d/iface
	$(INSTALL_BIN) ./files/prepare-mesh $(1)/usr/libexec/airoha-l2b-prepare-mesh
	$(INSTALL_BIN) ./files/airoha-l2b-auto $(1)/usr/sbin/
	$(INSTALL_BIN) ./files/airoha-l2b-auto.init $(1)/etc/init.d/airoha-l2b-auto
	$(INSTALL_CONF) ./files/airoha_l2b.config $(1)/etc/config/airoha_l2b
	$(INSTALL_DATA) ./files/95-airoha-l2b $(1)/etc/hotplug.d/iface/
endef
$(eval $(call BuildPackage,airoha-l2b-auto))
