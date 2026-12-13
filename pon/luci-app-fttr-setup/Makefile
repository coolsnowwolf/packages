# SPDX-License-Identifier: Apache-2.0
include $(TOPDIR)/rules.mk

LUCI_TITLE:=Simple FTTR setup and topology
LUCI_DEPENDS:=+luci-base +openwrt-fttr +rpcd-mod-ucode +ucode-mod-uci +ucode-mod-ubus +ucode-mod-fs +fttr-zte-mesh +zte-mesh
LUCI_PKGARCH:=all
PKG_VERSION:=0.1.0
PKG_RELEASE:=21
PKG_LICENSE:=Apache-2.0
PKG_PO_VERSION:=$(PKG_VERSION)-r$(PKG_RELEASE)

define Package/luci-app-fttr-setup/conffiles
/etc/config/fttr_setup
endef

include $(TOPDIR)/feeds/luci/luci.mk

# call BuildPackage: package scanner marker
