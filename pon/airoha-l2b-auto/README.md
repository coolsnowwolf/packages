# AN7581 native L2B profile selector

Optional, disabled-by-default script for QWRT AN7581 BSP PPE exposing
`/sys/module/an7581_bsp_ppe/parameters/bridge_l2b_vids`. Independent of ZTE
provisioning and FTTR's NPU port admission logic. It never creates bridges/VLANs
or changes physical port MACs, network/Wi-Fi/FTTR configuration or firewall.

## Verified driver restrictions

The tested Linux 5.4.302 module has five profile slots. Its initializer accepts
**tagged VIDs 1..4094 only**. VID 0 causes probe failure (`-EINVAL`), so untagged
traffic must not be represented as a VID 0 profile. The selector rejects VID 0,
invalid VIDs and more than five distinct profiles.

The driver can represent only one common three-byte prefix for active local
unicast Ethernet MAC addresses. The controller's default host veth MAC differs
from the physical devices' prefix. With this conflict, native L2B probe fails;
bringing that interface up after successful probing withdraws hardware admission
and falls back to CPU forwarding. The selector refuses incompatible prefixes.
Do not disable the driver's MAC protection or silently rewrite physical MACs.

`bridge_l2b_vids` is read-only (0444). Saving parameters in the stock modules.d
entry and rebooting did not apply them on the tested firmware. Profile selection
is therefore staged in `/etc/airoha-l2b.modules`, a private manifest, rather than
in modules.d. Optional late activation at START=99 reloads only the PPE module
once the network and Mesh host port exist. This is separately opted into with
`reload_on_start=1`. It briefly interrupts hardware acceleration; software
forwarding remains available. The background worker never automatically reloads
the driver on each network event. Changed VIDs require an explicit `activate`,
service restart or reboot with late activation enabled.

Activation checks module references and local MAC compatibility, then checks
**platform-driver status** (`native_l2b=1`, `admission=1`) after insertion.
Successful insmod or parameter readback alone does not prove probe success.
Failure reloads the previous module parameters. The script does not reboot.

## Selection and opt-in Mesh adaptation

* VLAN-unaware bridges: discover existing tagged 802.1Q upper devices by actual
  parent from `/proc/net/vlan/config`; do not infer VIDs from device names.
* VLAN-aware bridges: discover VIDs shared by two member ports, including ranges;
  bridge self entries are excluded. Bridges need at least two member ports.
* `list bridges` scopes discovery; `list vids` adds explicit VIDs; `list exclude`
  removes profiles. `auto=0` uses explicit VIDs only.

Optional `mesh_port_mac` is an **explicit administrator-selected unique unicast
MAC** for the controller's host-side `zmesh0` veth, using the same three-byte
prefix as br-lan. Select an unused address; local collision checking cannot prove
absence of a collision with an offline remote device. The helper changes only
this synthetic host veth, and never the sandbox's controller identity or physical
interfaces. The accompanying zte-mesh attach hook applies it on each port
recreation. Without the optional helper/configuration, attach behaves as before.
This adapter targets the default br-lan/zmesh0 integration.

## Usage

```sh
airoha-l2b-auto plan
uci set airoha_l2b.main.enabled='1'
# For the tested read-only driver, explicitly opt into late activation:
uci set airoha_l2b.main.reload_on_start='1'
# Set mesh_port_mac to a verified unused MAC with br-lan's prefix if needed.
uci commit airoha_l2b
/etc/init.d/airoha-l2b-auto enable
/etc/init.d/airoha-l2b-auto start
airoha-l2b-auto status
```

A procd worker reconciles every 20 seconds, plus UCI/interface reload events.
`state=active` requires matching profiles and active driver admission. It is not
proof of actual flow hits or throughput. Writable driver variants can update
parameters with serialized writes and readback; these variants are untested.

Stopping restores the manifest and writable parameters captured before the
first change this boot, unless another writer changed them. It does not reload
hardware or undo an explicitly configured Mesh MAC. To revert an activated
read-only module, disable this service, remove the Mesh MAC override and reboot.
Do not run alongside another L2B selector such as airoha-ppe-auto.

## Validation

`python3 tests/test_profiles.py`: isolated shell fixtures cover selection,
ranges, limits, invalid/zero VIDs, read-only staging, restoration, MAC conflicts
and distinguishing parameter matching from actual engine readiness. Flock is
stubbed on macOS; the target uses real flock. Shell syntax and the attach patch
are checked independently. Full OpenWrt package/image compilation is pending.

Generate real same-VLAN traffic across bridge ports and inspect native hit
updates/bound flows to verify acceleration. VLAN isolation and throughput require
physical tests; zero exported counters alone do not establish absence of traffic.

### FTTR reboot test limitation

Late activation was observed after a real reboot with VID 46, native_l2b=1 and
admission=1, after aligning the synthetic host veth MAC. However, both child ONUs
remained in O5 while their data carriers and management IP connectivity did not
recover; identity collection retried and no native hardware hits were observed.
The feature was disabled and the original module setup restored for recovery.
An original-configuration reboot still showed O5 with failed OMCI identity reads,
so L2B causation is not established. Both child ONUs recovered after a child
power cycle with native L2B disabled: identity verified, data carriers up,
management IPs reachable, and both operational BSS names matched root profiles.
The restored live PPE module then had nonzero references; manual activation was
correctly refused. No force-unload was performed. Native L2B remains disabled.
This is **not a successful L2B end-to-end validation**. The PR remains draft
pending isolation of this issue and a clean traffic/isolation test. In particular,
do not enable reload_on_start in an unattended FTTR installation based on the
engine readiness check alone.
