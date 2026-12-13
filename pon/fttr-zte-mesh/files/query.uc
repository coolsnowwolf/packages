// SPDX-License-Identifier: Apache-2.0
'use strict';
import { readfile } from 'fs';
import { cursor } from 'uci';
import { guard } from 'fttr.zte_recovery';
for (;;) {
 let c = cursor(), state = {};
 if (c.get('fttr_zte_mesh', 'main', 'enabled') != '1') break;
 if (c.get('fttr_zte_mesh', 'main', 'follow_root') == '1')
  system(['/usr/libexec/fttr-zte-mesh/follow-root', '--once']);
 try { state = json(readfile('/var/run/zte-mesh/state.json') ?? '{}'); } catch (e) {}
 const bridge = c.get('zte_mesh', 'main', 'bridge') ?? 'br-lan';
 if (state.running) for (let node in state.nodes ?? []) {
  if (node.online && node.zte && match(node.mac ?? '', /^[0-9a-f]{2}(:[0-9a-f]{2}){5}$/))
   system(['/usr/libexec/fttr-zte-mesh/query', bridge, node.mac, 'query']);
 }
 guard(c, state, bridge);
 sleep(20000);
}
