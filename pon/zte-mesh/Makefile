# SPDX-License-Identifier: GPL-2.0-only
include $(TOPDIR)/rules.mk

PKG_NAME:=zte-mesh
PKG_VERSION:=0.1.0
PKG_RELEASE:=3
PKG_SOURCE_VERSION:=0df93c7f4255462b47aee233e7c9683f650a6fe9
PKG_SOURCE:=$(PKG_NAME)-$(PKG_SOURCE_VERSION).tar.gz
PKG_SOURCE_URL:=https://codeload.github.com/cnjn/zte-mesh/tar.gz/$(PKG_SOURCE_VERSION)?
PKG_HASH:=b5fbdb947f80e6ffb7a79163ad4d4b3b330a3213da54e9646a77ea8fc9064673
PKG_BUILD_DIR:=$(BUILD_DIR)/$(PKG_NAME)-$(PKG_SOURCE_VERSION)
PKG_LICENSE:=GPL-2.0-only
PKG_URL:=https://github.com/cnjn/zte-mesh
# The upstream archive includes the ARM32 vendor runtime. Never share builds.
PKG_FLAGS:=nonshared

include $(INCLUDE_DIR)/package.mk

define Package/zte-mesh
  SECTION:=net
  CATEGORY:=Network
  SUBMENU:=PON
  TITLE:=Sandboxed ZTE MultiAP controller
  DEPENDS:=@aarch64 +@KERNEL_NAMESPACES +@KERNEL_IPC_NS +@KERNEL_NET_NS \
	+ip-full +kmod-veth +kmod-sched-core +uci +ubus +rpcd +jsonfilter
endef

define Package/zte-mesh/description
  Runs the upstream ZTE vendor controller in private IPC, mount and network
  namespaces. Requires kernel CONFIG_COMPAT and SysV IPC support. Disabled
  until the administrator configures and enables the intended Wi-Fi profile.
endef

define Build/Prepare
	$(call Build/Prepare/Default)
	mkdir -p $(PKG_BUILD_DIR)/runtime
	tar -C $(PKG_BUILD_DIR)/runtime -xzf $(PKG_BUILD_DIR)/openwrt/zte-mesh/zte-mesh-runtime.tar.gz
	$(SED) 's,/run/zte-mesh,/var/run/zte-mesh,g' $(PKG_BUILD_DIR)/openwrt/zte-mesh/files/zte-mesh.init $(PKG_BUILD_DIR)/openwrt/zte-mesh/files/luci.zte-mesh $(PKG_BUILD_DIR)/openwrt/zte-mesh/files/wlan-sync
endef

define Build/Configure
endef

define Build/Compile
	$(TARGET_CC) $(TARGET_CFLAGS) -std=c11 -O2 -Wall -DSERVICE_HOST_STATE=\"/var/run/zte-mesh\" $(TARGET_LDFLAGS) -o $(PKG_BUILD_DIR)/ns-run $(PKG_BUILD_DIR)/ns-run.c $(PKG_BUILD_DIR)/controller-net.c
	$(TARGET_CC) $(TARGET_CFLAGS) -std=c11 -O2 -Wall $(TARGET_LDFLAGS) -o $(PKG_BUILD_DIR)/mesh-search $(PKG_BUILD_DIR)/enroller.c
endef

define Package/zte-mesh/install
	$(INSTALL_DIR) $(1)/usr/lib/zte-mesh $(1)/usr/libexec/zte-mesh $(1)/usr/libexec/rpcd $(1)/etc/init.d $(1)/etc/config
	$(CP) $(PKG_BUILD_DIR)/runtime/root $(1)/usr/lib/zte-mesh/
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/ns-run $(PKG_BUILD_DIR)/mesh-search $(1)/usr/libexec/zte-mesh/
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/openwrt/zte-mesh/files/attach $(PKG_BUILD_DIR)/openwrt/zte-mesh/files/wlan-sync $(1)/usr/libexec/zte-mesh/
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/openwrt/zte-mesh/files/zte-mesh.init $(1)/etc/init.d/zte-mesh
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/openwrt/zte-mesh/files/luci.zte-mesh $(1)/usr/libexec/rpcd/
	$(INSTALL_CONF) ./files/zte_mesh $(1)/etc/config/zte_mesh
endef

define Package/zte-mesh/conffiles
/etc/config/zte_mesh
endef

$(eval $(call BuildPackage,zte-mesh))
