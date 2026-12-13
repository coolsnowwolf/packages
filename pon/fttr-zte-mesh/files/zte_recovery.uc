// SPDX-License-Identifier: Apache-2.0
'use strict';
import { readfile, writefile, stat, rename } from 'fs';
import { connect } from 'ubus';

const history = '/var/run/fttr-zte-mesh-recovery.json';
let sample = null;

function text(path) {
 return trim(readfile(path) ?? '');
}

// The optical transmitter is shared. Never interrupt a second child, a
// provisioning operation, or a bridge which is still forwarding user data.
function candidate(c, state, bridge) {
 if ((c.get('fttr_zte_mesh', 'main', 'auto_recover') ?? '1') != '1' ||
     c.get('fttr_zte_mesh', 'main', 'enabled') != '1' ||
     c.get('zte_mesh', 'main', 'enabled') != '1' ||
     c.get('zte_mesh', 'main', 'mesh_role') != 'master' ||
     text('/tmp/sysinfo/board_name') != 'h3c,hm2004-du' || !state.running) return null;

 const now = time();
 const recent = (t, limit) => t > 0 && now >= t && now - t < limit;
 const observed = json(readfile('/tmp/fttr-zte-mesh-bss.json') ?? '{}');
 if (!recent(stat('/var/run/zte-mesh/state.json')?.mtime, 30) ||
     !recent(observed.timestamp, 15) || type(observed.nodes) != 'array' ||
     length(filter(observed.nodes, (n) => n.seen > now || recent(n.seen, 90)))) return null;

 const bus = connect();
 const topology = bus?.call('fttr', 'get_topology', {});
 const optical = bus?.call('fttr', 'optical_status', {});
 bus?.disconnect();
 if (optical?.status != 'success' || optical.actor_state != 'enabled' ||
     !optical.desired_enabled || !optical.tx_enabled || !optical.hardware_ready ||
     optical.cleanup_pending) return null;
 const onus = filter(topology?.nodes ?? [], (n) => n.detail?.kind == 'onu');
 if (length(onus) != 1) return null;
 const onu = onus[0].detail;
 if (onu.vendor != 'ZTEG' || onu.model != 'G1612' || !onu.identity_current ||
     !match(onu.serial_number ?? '', /^ZTEG[0-9A-F]{8}$/) ||
     onu.registration != 'o5_operation' || onu.business?.phase != 'verified' ||
     onu.binding?.pending_restart) return null;
 const links = filter(topology.links ?? [], (l) => l.target == onus[0].id && l.relation == 'pon_logical');
 const port = links[0]?.data_interface;
 if (length(links) != 1 || !links[0].carrier || !match(port ?? '', /^fttr[1-4]$/)) return null;
 const op = json(readfile('/tmp/fttr-zte-mesh-op-' + onu.serial_number + '.json') ?? '{}');
 if (op.started > now || recent(op.started, 90)) return null;

 const net = '/sys/class/net/';
 for (let i = 1; i <= 4; i++) {
  const dev = 'fttr' + i;
  if (text(net + dev + '/carrier') != (dev == port ? '1' : '0')) return null;
 }
 if (!stat(net + bridge + '/brif/' + port) || text(net + port + '/brport/state') != '3') return null;
 const counter = (name) => text(net + port + '/statistics/' + name);
 const rx = counter('rx_bytes'), packets = counter('rx_packets'), tx = counter('tx_packets');
 for (let v in [rx, packets, tx]) if (!match(v, /^[0-9]+$/)) return null;
 return { serial: onu.serial_number, port, generation: onu.business.generation,
          rx: int(rx), packets: int(packets), tx: int(tx), up: int(text('/proc/uptime')) };
}

// The stalled G1612 sends only a 103-byte 1905.1 report every 30 seconds.
// fttrN counts 89 bytes after the Ethernet header. Silence alone is ambiguous.
function stalled(s) {
 const prev = sample;
 sample = s;
 if (!s || !prev || s.serial != prev.serial || s.port != prev.port ||
     s.generation != prev.generation || s.up <= prev.up || s.up - prev.up > 45 ||
     s.tx < prev.tx) return false;
 const count = s.packets - prev.packets;
 if (count < 0 || count > 1 || s.rx - prev.rx != count * 89) return false;
 s.start = prev.start ?? prev.up;
 s.reports = (prev.reports ?? 0) + count;
 s.initial_tx = prev.initial_tx ?? prev.tx;
 if (s.up - s.start < 120) return false;
 sample = null;
 return s.reports >= 3 && s.reports <= 5 && s.tx > s.initial_tx;
}

// Monotonic time and tmpfs keep the limit across controller/poll restarts,
// without carrying stale deadlines into the next boot or writing flash.
function admit(up) {
 const times = json(readfile(history) ?? '[]');
 if (type(times) != 'array' || length(filter(times, (t) => type(t) != 'int' || t < 0 || t > up))) return false;
 const recent = filter(times, (t) => up - t < 3600);
 if (length(recent) >= 2 || (length(recent) && up - recent[0] < 300)) return false;
 push(recent, up);
 const data = sprintf('%J', recent);
 return writefile(history + '.new', data) == length(data) && rename(history + '.new', history);
}

export function guard(c, state, bridge) {
 try {
  const s = candidate(c, state, bridge);
  if (stalled(s) && admit(s.up))
   system(['/usr/libexec/fttr-zte-mesh/recover', s.port, '' + s.rx]);
 } catch (e) {
  // An incomplete snapshot cannot prove a stall. Keep polling Mesh as usual.
  sample = null;
 }
};
