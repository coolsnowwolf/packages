// SPDX-License-Identifier: Apache-2.0
'use strict';
import { readfile, writefile, stat, access, unlink, chmod } from 'fs';
import { cursor } from 'uci';
import { connect } from 'ubus';

function read_json(path) {
 try { return json(readfile(path) ?? '{}'); } catch (e) { return {}; }
}
function enabled(c) {
 return c.get('fttr_zte_mesh', 'main', 'enabled') == '1' &&
  c.get('zte_mesh', 'main', 'enabled') == '1' &&
  c.get('zte_mesh', 'main', 'mesh_role') == 'master';
}
function can_enable(c) {
 return c.get('fttr_zte_mesh', 'main', 'enabled') == 'auto' &&
  c.get('fttr_zte_mesh', 'main', 'follow_root') == '1' &&
  c.get('zte_mesh', 'main', 'enabled') == '0' &&
  c.get('zte_mesh', 'main', 'mesh_role') == 'master';
}
function serial_ok(serial) {
 return type(serial) == 'string' && !!match(serial, /^[A-Z0-9]{12}$/);
}
function wireless(c) {
 let profiles = {};
 c.foreach('wireless', 'wifi-iface', (ap) => {
  const radio = c.get_all('wireless', ap.device);
  if (!radio || radio.disabled == '1' || ap.disabled == '1' || ap.mode != 'ap' || !ap.ssid ||
      index(type(ap.network) == 'array' ? ap.network : split(ap.network ?? '', /\s+/), 'lan') < 0) return;
  let band = radio.band;
  if (!band && radio.hwmode) band = match(radio.hwmode, /a$/) ? '5g' : (match(radio.hwmode, /[bg]$/) ? '2g' : null);
  if ((band != '2g' && band != '5g') || profiles[band]) return;
  profiles[band] = { ssid: ap.ssid };
 });
 return profiles;
}
export function status() {
 const c = cursor();
 if (!enabled(c)) return { available: false, can_enable: can_enable(c), routers: [] };
 const observed = read_json('/tmp/fttr-zte-mesh-bss.json');
 const state = read_json('/var/run/zte-mesh/state.json');
 const now = time();
 const recent = (ts, age) => ts > 0 && ts <= now && now - ts < age;
 const controller_fresh = state.running && recent(stat('/var/run/zte-mesh/state.json')?.mtime, 30);
 const snapshot_fresh = recent(observed.timestamp, 15);
 const profiles = wireless(c);
 const leasefile = c.get_first('dhcp', 'dnsmasq', 'leasefile') ?? '/tmp/dhcp.leases';
 const leases = map(split(readfile(leasefile) ?? '', '\n'), (line) => split(trim(line), /\s+/));
 const arp = map(split(readfile('/proc/net/arp') ?? '', '\n'), (line) => split(trim(line), /\s+/));
 const lan = c.get('zte_mesh', 'main', 'bridge') ?? 'br-lan';
 let routers = [];
 for (let peer in observed.nodes ?? []) {
  if (!serial_ok(peer.serial) || !match(peer.mac ?? '', /^[0-9a-f]{2}(:[0-9a-f]{2}){5}$/)) continue;
  if (!recent(peer.seen, 90) ||
      length(filter(observed.nodes ?? [], (n) => n.serial == peer.serial && recent(n.seen, 90))) != 1) continue;
  const node = filter(state.nodes ?? [], (n) => lc(n.mac ?? '') == peer.mac && n.zte)[0];
  const fresh = controller_fresh && snapshot_fresh && node?.online;
  const matching = filter(leases, (l) => length(l) >= 3 && lc(l[1] ?? '') == peer.mac && (int(l[0]) == 0 || int(l[0]) > time()));
  let ip = length(matching) == 1 ? matching[0][2] : null;
  const neighbors = filter(arp, (a) => a[5] == lan && a[2] == '0x2' && lc(a[3] ?? '') == peer.mac);
  if (length(neighbors) == 1) ip = neighbors[0][0];
  let matched = length(profiles) > 0;
  for (let band in profiles) if (!filter(peer.bss ?? [], (b) => b.band == band && b.ssid == profiles[band].ssid)[0]) matched = false;
  let sync = fresh ? (matched ? 'mesh_name_match' : 'mesh_drift') : 'mesh_waiting';
  const op = read_json('/tmp/fttr-zte-mesh-op-' + peer.serial + '.json');
  let phase = null;
  if (op.started) {
   const confirmed = fresh && peer.seen > op.started;
   phase = confirmed || !recent(op.started, 90) ? 'completed' : 'pending';
   if (phase == 'pending') sync = 'pending';
  }
  push(routers, { serial: peer.serial, ip, sync, phase, operation: op.started,
   sync_source: 'zte_mesh', sync_detail: 'Reported SSID names only; credentials are not read back.' });
 }
 return { available: true, controller_running: !!controller_fresh, routers };
};
// A newly enrolled ONU may not have sent its first topology response yet.
export function waiting(serial) {
 if (!serial_ok(serial)) return null;
 const started = read_json('/tmp/fttr-zte-mesh-op-' + serial + '.json').started;
 const pending = started && started <= time() && time() - started < 90;
 return { sync: pending ? 'pending' : 'mesh_waiting', sync_source: 'zte_mesh',
  operation: started, phase: pending ? 'pending' : (started ? 'completed' : null) };
};

export function apply_all(req, topology) {
 const serials = req.args.serials;
 if (type(serials) != 'array' || !length(serials) || length(serials) > 16 ||
     length(filter(serials, serial_ok)) != length(serials)) return { error: 'invalid_device' };
 const c = cursor();
 // Only a confirmed FTTR setup action supplies the controller topology.
 const activate = !!topology && can_enable(c);
 if ((!activate && !enabled(c)) ||
     c.get('fttr_zte_mesh', 'main', 'follow_root') != '1' || !access('/etc/init.d/zte-mesh'))
  return { error: 'zte_mesh_unavailable' };
 if (!topology) {
  const bus = connect();
  topology = bus?.call('fttr', 'get_topology', {});
  bus?.disconnect();
 }
 if (!topology) return { error: 'service_unavailable' };
 const started = time();
 let results = {}, selected = [];
 for (let serial in uniq(serials)) {
  const node = filter(topology.nodes ?? [], (n) => uc(n.detail?.serial_number ?? '') == serial &&
   n.detail?.vendor == 'ZTEG' && n.detail?.registration == 'o5_operation')[0];
  if (!node) { results[serial] = { error: 'device_offline' }; continue; }
  if (activate && node.detail.model != 'G1612') {
   results[serial] = { error: 'unsupported_device' }; continue;
  }
  const path = '/tmp/fttr-zte-mesh-op-' + serial + '.json';
  const previous = read_json(path);
  if (!activate && previous.started && previous.started <= started && started - previous.started < 10) {
   results[serial] = { started: true, operation: previous.started }; continue;
  }
  push(selected, serial);
 }
 if (!length(selected)) return { results };
 for (let serial in selected) {
  const path = '/tmp/fttr-zte-mesh-op-' + serial + '.json';
  if (!writefile(path, sprintf('%J', { started }))) {
   for (let pending in selected) unlink('/tmp/fttr-zte-mesh-op-' + pending + '.json');
   return { error: 'save_failed' };
  }
  chmod(path, 0600);
 }
 // One controller action for the whole batch; never restart once per ONU.
 const command = ['/usr/libexec/fttr-zte-mesh/apply'];
 if (activate) push(command, '--enable');
 const ok = system(command) == 0;
 for (let serial in selected) {
  if (!ok) unlink('/tmp/fttr-zte-mesh-op-' + serial + '.json');
  results[serial] = ok ? { started: true, operation: started } : { error: 'zte_mesh_sync_failed' };
 }
 return { results };
};
