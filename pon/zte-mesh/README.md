# Sandboxed ZTE MultiAP controller

This package imports the pinned source and runtime packaging from
https://github.com/cnjn/zte-mesh at commit
`0df93c7f4255462b47aee233e7c9683f650a6fe9`.

It downloads the upstream archive instead of adding vendor binaries to this feed.
The upstream archive includes proprietary ARM32 code; builds are marked
`nonshared`, and the source wrapper retains the upstream GPL-2.0-only metadata.
Consult upstream for runtime provenance and support. It requires an AArch64 kernel
with AArch32 compat and SysV IPC, not merely an AArch64 userspace.

The launcher patch keeps inherited-fd isolation on Linux 5.4 by enumerating
`/proc/self/fd` when `close_range` returns ENOSYS. Other errors remain fatal.
The host exchange directory is `/var/run/zte-mesh`; the private runtime continues
to see `/run/zte-mesh`. Host init/rpcd helpers use the host path.

There is no default SSID or password and the service is disabled by default.
`fttr-zte-mesh` provides explicit opt-in LAN profile following and FTTR setup
integration. See its README for enabling and validation instructions.

The enrollment helper retains its pre-bridge ETH_P_ALL tap but attaches an
EtherType socket filter before reading packets. Only untagged IEEE 1905 frames
reach userspace, matching the existing parser's accepted receive set. This
avoids waking and copying ordinary LAN traffic into mesh-search during downloads.
Filter attachment failure is fatal and restores the original promiscuous state.
See `tests/` for the regression test using actual Linux kernel socket filtering.
