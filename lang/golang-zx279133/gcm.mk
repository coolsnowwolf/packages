# Use a private overlay per consumer. Never modify the shared Go toolchain.
ZX279133_GCM_DIR:=$(TOPDIR)/feeds/packages/lang/golang-zx279133
PKG_FILE_DEPENDS+=$(ZX279133_GCM_DIR)

define Build/Compile
	$(GO_PKG_VARS) python3 $(ZX279133_GCM_DIR)/overlay.py --out $(PKG_BUILD_DIR)/.zx279133-overlay
	$(call GoPackage/Build/Compile,-overlay=$(PKG_BUILD_DIR)/.zx279133-overlay/overlay.json)
endef
