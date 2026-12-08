# ZTE Mesh provisioning for FTTR

This optional package connects an independently running ZTE MultiAP controller
with the FTTR setup page. Optical O5 registration and OMCI bridge readback alone
are not evidence that a ZTE child applied its wireless configuration.

## Scope

- `zte-mesh` fetches a hash-checked, pinned cnjn/zte-mesh source archive. The
  archive contains the upstream ARM32 vendor runtime; it is not vendored here.
  The launcher is rebuilt for the target, with a Linux 5.4 `close_range` fallback.
- `fttr-zte-mesh` observes topology responses, checks the repeated ZTE serial
  against the OMCI device serial, and resolves the corresponding MAC via DHCP/ARP.
- Operational BSS reports are compared with the host's current enabled LAN AP
  names. The UI deliberately says **names synchronized**, not verified password.
  Stale snapshots, stopped controllers and ambiguous serials cannot report success.
- The FTTR setup action routes supported ZTE devices through this controller.
  A batch starts the controller once, while non-ZTE devices retain the existing
  stage-all/activate/start flow.
- The profile follower writes only `zte_mesh`, never `wireless`, `network` or
  optical registers. There is no AP Web login fallback and no stored AP password.

## Enable explicitly

Both packages default to disabled. On an AArch64 device the kernel must provide
AArch32 compat, SysV IPC, namespaces, veth and traffic control. The host must have
one LAN AP profile for each of 2.4 and 5 GHz. This implementation accepts printable
ASCII names of 1–31 bytes, and none/psk2/psk-mixed/sae/sae-mixed security; the child
firmware must also support the selected security. Unsupported profiles fail closed.

After installing `fttr-zte-mesh`:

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
an OpenWrt `ucode` executable; it mocks all files, UCI, ubus and process dispatch.
The provider tests cover stale/mismatched/ambiguous evidence, invalid/offline
targets, batch deduplication, dispatch failure and disabled operation.

The four C programs were cross-compiled for aarch64/musl; package/image builds
for additional targets and long-running FTTR recovery remain to be exercised.
No firmware image, capture, cookie, password, personal network address or serial
number is included in the tests or this change.
