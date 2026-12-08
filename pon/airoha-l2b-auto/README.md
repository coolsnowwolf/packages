# AN7581 native L2B profile selector

Optional, disabled-by-default script for the QWRT AN7581 BSP PPE driver exposing
`/sys/module/an7581_bsp_ppe/parameters/bridge_l2b_vids`. This is independent of ZTE
configuration provisioning and does not replace FTTR's NPU port admission logic.

The tested Linux 5.4.302 module has a five-element ushort parameter array.
This selector deliberately refuses more than five profiles instead of silently
dropping VLANs. Other drivers/versions require verifying this limit first.

Automatic discovery considers Linux bridges with at least two member ports:

* VLAN-unaware bridge: VID 0 for untagged traffic, plus existing 802.1Q upper
  devices whose actual parent is that bridge, from `/proc/net/vlan/config`.
* VLAN-aware bridge: VIDs shared by at least two member ports, including ranges
  in `bridge vlan show`. Bridge self entries are excluded.
* Optional `list bridges` scopes discovery. `list vids` adds explicit profiles;
  `list exclude` removes profiles. VIDs must be integers in 0..4094. VID 0 is the
  driver's untagged profile and counts toward the five-profile limit.

Discovery is a candidate list, not proof that every candidate is offloadable.
Kernel admission still determines eligible ports/flows and enforces forwarding.
The script never creates VLANs, changes bridge membership, disables filtering,
or changes firewall, Wi-Fi, optical or global bridge-offload settings. A disabled
driver bridge-offload switch remains disabled.

## Usage

```sh
airoha-l2b-auto plan                   # read-only preview
uci set airoha_l2b.main.enabled='1'
uci commit airoha_l2b
/etc/init.d/airoha-l2b-auto enable
/etc/init.d/airoha-l2b-auto start
airoha-l2b-auto status
```

The procd worker reconciles every 20 seconds, plus interface hotplug and UCI
reload triggers. The tested firmware exposes this parameter read-only (0444),
so profiles are saved atomically in `/etc/modules.d/60-airoha-an7581-ppe` for
the **next module load or reboot**. The script reports
`pending-driver-reload-or-reboot` until runtime readback matches. It does not
unload a live forwarding driver or reboot the router. VLANs changed after module
load therefore require another module load/reboot before their new selection is
active; this service cannot make a read-only driver dynamically reconfigure.

For drivers exposing a writable parameter, writes are serialized with flock
and checked by reading the driver parameter back. Unchanged selections do not
write the driver parameter. Existing unrelated autoload arguments are preserved.
To use only explicit VIDs, set `auto=0`. Restart the service after changing its
enabled flag; reload updates profile selection for an already running service.

Stopping restores the autoload file and, if writable, the parameter captured
before the first change during this boot. This cannot undo a profile already
loaded at boot; restore the boot file then reboot for that case. Restoration
refuses to overwrite a subsequent external writer's value.
Do not run this alongside another L2B selector such as `airoha-ppe-auto`.

```sh
/etc/init.d/airoha-l2b-auto stop
/etc/init.d/airoha-l2b-auto disable
```

For hardware verification, generate real same-VLAN traffic between bridge ports
and inspect `native_l2b`, `native_hit_updates` and bound flow information in the
driver's platform `status` and PPE debugfs. Driver zero counters alone are not
proof of no acceleration. Throughput, isolation between VLANs, and forwarding
across every desired port need physical tests; parameter readback proves only
configuration. Full OpenWrt package/image compilation is not yet validated.

Run `python3 tests/test_profiles.py` for isolated selection/rollback tests.
These fixture tests stub flock on macOS; deployment uses the actual flock tool.
