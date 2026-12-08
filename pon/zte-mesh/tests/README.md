# Kernel receive-filter regression test

After applying the package patches to the pinned upstream archive, build
`test-filter.c` with `-I<patched-source>` for a Linux target and execute it there.
It attaches the exact enrollment filter to isolated AF_UNIX datagram socket pairs
and uses real kernel filtering. It does not transmit onto a network interface.

The 27 cases cover every truncated prefix shorter than the Ethernet type field,
full untagged 1905 frames from 14 to 4096 bytes, and rejection of ordinary IPv4,
IPv6, ARP, VLAN, provider VLAN, LLDP and invalid Ethernet types. Accepted frames
must be byte-for-byte intact. Tagged 1905 frames remain unsupported by the
existing enrollment parser; this change preserves its accepted receive set.

This was cross-compiled for AArch64/musl and passed on the QWRT 5.4.302 target.
Full OpenWrt package/image compilation is not covered by this test.
