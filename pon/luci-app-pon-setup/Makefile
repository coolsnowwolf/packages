# SPDX-License-Identifier: Apache-2.0
include $(TOPDIR)/rules.mk

LUCI_TITLE:=PON Internet and IPTV setup wizard
LUCI_DEPENDS:=@(TARGET_airoha_an7581||TARGET_airoha_an7583) +luci-base +airoha-ponctl +airoha-pond +ppp-mod-pppoe +firewall4 +kmod-nft-bridge
LUCI_PKGARCH:=all
PKG_VERSION:=0.1.0
PKG_RELEASE:=8
PKG_LICENSE:=Apache-2.0

include $(TOPDIR)/feeds/luci/luci.mk

# call BuildPackage: package scanner marker
