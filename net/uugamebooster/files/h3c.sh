prepare_h3c_info() {
	local mac
	read -r mac < /sys/class/net/br-lan/address || return 1
	mkdir -p /var/tmp/uu || return 1
	cat > /var/tmp/uu/h3c_info <<-INFO
	productname=OpenWrt
	ethaddr=$mac
	hardversion=VER.A
	bootversion=100
	manucode=$mac
	INFO
}
