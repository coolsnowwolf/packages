# ZTE Mesh provisioning for FTTR

`luci-app-fttr-setup` brings in both `fttr-zte-mesh` and `zte-mesh`. The
integration joins optical registration, Mesh topology and wireless reports for
the same child. The FTTR page and the standalone rpcd object share one ucode
module so the setup request can run without calling back into rpcd.

## Scope

- `zte-mesh` fetches a hash-checked, pinned cnjn/zte-mesh source archive. The
  archive contains the upstream ARM32 vendor runtime; it is not vendored here.
  The launcher is rebuilt for the target, with a Linux 5.4 `close_range` fallback.
- `fttr-zte-mesh` observes topology responses, checks the repeated ZTE serial
  against the OMCI device serial, and resolves the corresponding MAC via DHCP/ARP.
- Operational BSS reports are compared with the host's current enabled LAN AP
  names. The green **Configuration synchronized** check for a ZTE device
  requires fresh matching names and an online controller. Its tooltip explains
  that passwords cannot be read back. Stale snapshots, stopped controllers and
  ambiguous serials cannot report success.
- The FTTR setup action routes supported ZTE devices through this controller.
  A batch starts the controller once, while non-ZTE devices retain the existing
  stage-all/activate/start flow.
- The profile follower writes the wireless profiles into `zte_mesh` and leaves
  the host's `wireless`, `network` and optical settings unchanged. It neither
  uses nor sets the child's Web administrator password.

## First configuration push

The controller is initially disabled. In **FTTR Setup → Network Management**,
confirm **Push Configuration** for a registered G1612 or use **Sync All
Sub-routers**. With the default `fttr_zte_mesh.main.enabled=auto` this first
action validates the two host profiles and enables both services. An explicit
`0` opts out. A previously configured agent is left alone. The controller and
observer start automatically on subsequent boots, including upgrades that
preserve configuration. They rebuild live node information from current reports.

On an AArch64 device the kernel must provide
AArch32 compat, SysV IPC, namespaces, veth and traffic control. The host must have
one LAN AP profile for each of 2.4 and 5 GHz. This implementation accepts printable
ASCII names of 1–31 bytes, and none/psk2/psk-mixed/sae/sae-mixed security.
The child firmware must also support the selected security. The BSP names
`psk1psk2` and `psk2sae` map to `psk-mixed` and `sae-mixed`.

For manual activation with a master profile, use the following commands.

```sh
uci set fttr_zte_mesh.main.enabled=1
uci set zte_mesh.main.enabled=1
uci commit fttr_zte_mesh
uci commit zte_mesh
/usr/libexec/fttr-zte-mesh/follow-root --prepare
/etc/init.d/zte-mesh enable
/etc/init.d/zte-mesh start
/etc/init.d/fttr-zte-mesh enable
/etc/init.d/fttr-zte-mesh start
/etc/init.d/rpcd restart
```

Enabling this publishes the host LAN Wi-Fi profiles to compatible children.
Open host networks are intentionally kept open; no replacement password is
invented. The nonsecret `unused-open-profile` field only satisfies the upstream
runtime's parser when BeaconType is zero and does not enable PSK authentication.
The controller is wired-backhaul/master-only: host radio configuration is unchanged.

Disable `fttr_zte_mesh.main.follow_root` to stop automatic profile tracking.
Do not use the FTTR copy-main-Wi-Fi action with tracking disabled. Stop and disable
both services to return to optical-only operation. This does not restore a child's
previous wireless settings. A bridge/topology observation is not a guarantee that
management HTTP is routable from another subnet or through a client VPN.

## Automatic G1612 bridge recovery

With the Mesh controller enabled, the existing 20-second poller also checks
for a stalled G1612 bridge on HM2004-DU. The check defaults to enabled, including
when a preserved configuration has no `auto_recover` option. Set
`fttr_zte_mesh.main.auto_recover=0` to disable this check.

Recovery requires a single registered G1612, a verified OMCI service, one
forwarding FTTR port, and a live controller and observer with no fresh BSS
reports. Over a continuous 120-second window, the port must transmit and
receive only the observed heartbeat pattern (3–5 packets of 89 counted bytes).
An idle port, a missing IP alone, other received traffic, another active port
or a recent configuration push prevents recovery.

The poller stops only the FTTR service for 35 seconds and starts it again
using the saved optical settings. This interrupts the shared optical link.
Attempts are at least five minutes apart and limited to two per rolling hour.
Retry history lives in `/var/run/fttr-zte-mesh-recovery.json` and resets on
reboot. Check `logread -e fttr-zte-mesh` for the stop and start events and
`ubus call fttr-setup status` for the current node and synchronization state.

## Validation

The deployment this change was derived from used H3C HM2004-DU, QWRT/Linux
5.4.302, and two G1612 children (V1.0.6P2T2 and V1.0.6P2T4). M1/M2 message IDs
matched, Web readback changed from factory names to the host profiles, and fresh
over-the-air scans confirmed both bands. No Web configuration writes were used.
Host network/wireless/optical configuration files were unchanged. This is not a
claim that every firmware variant, security mode or roaming policy was tested.

Run native decoder tests with `python3 tests/run-tests.py`. They use synthetic
identifiers only and ASan/UBSan. Generate a side-effect-free provider test with
`python3 tests/provider-tests.py /tmp/provider-test.uc`, then run that file with
an OpenWrt `ucode` executable. It mocks files, UCI, ubus and process dispatch.
The provider tests cover stale/mismatched/ambiguous evidence, invalid/offline
targets, batch deduplication, activation, explicit opt-out, dispatch failure
and missing reports.

Generate the recovery tests with `python3 tests/recovery-tests.py /tmp/recovery-test.uc`
and run `ucode /tmp/recovery-test.uc`. These exercise the observation window,
suppression conditions and retry budget with simulated counters and services.

The four C programs were cross-compiled for aarch64/musl; package/image builds
for additional targets and long-running FTTR recovery remain to be exercised.
No firmware image, capture, cookie, password, personal network address or serial
number is included in the tests or this change.
