#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate a ucode exercise with only simulated files, ubus and service calls."""
import pathlib
import re
import sys

source = (pathlib.Path(__file__).resolve().parents[1] / 'files/zte_recovery.uc').read_text()
source = re.sub(r'^import[^\n]+\n', '', source, flags=re.M).replace('export function ', 'function ')
source = source.replace('system([', 'dispatch([')
fixtures = r'''
const now = time();
let runs = 0, clock = 200, enabled = null, run = true, optical = true;
const node = {id:'onu:ZTEG00000001', detail:{kind:'onu', model:'G1612', vendor:'ZTEG',
 serial_number:'ZTEG00000001', identity_current:true, registration:'o5_operation',
 business:{phase:'verified', generation:1}}};
const topology = {nodes:[node],links:[{target:node.id,relation:'pon_logical',data_interface:'fttr1',carrier:true}]};
let observed = {timestamp:now,nodes:[]};
let fs = {}, writable = true;
const sys = '/sys/class/net/fttr1/';
const stats = sys + 'statistics/';
const marker = '/var/run/fttr-zte-mesh-recovery.json';
const config = {get:function(c,s,k) {
 if (k == 'auto_recover') return enabled;
 if (k == 'mesh_role') return 'master';
 if (k == 'enabled') return '1';
}};
function readfile(path) {
 if (path == '/tmp/fttr-zte-mesh-bss.json') return sprintf('%J',observed);
 if (path == '/proc/uptime') return clock + '.12 99.2';
 return fs[path];
}
function stat(path) {
 if (path == '/var/run/zte-mesh/state.json') return {mtime:now};
 if (path == '/sys/class/net/br-lan/brif/fttr1') return {};
}
function writefile(path,data) {
 if (!writable) return null;
 fs[path] = data;
 return length(data);
}
function rename(from,to) {fs[to]=fs[from]; return true;}
function connect() { return {call:function(obj,method) {
 if (method == 'get_topology') return topology;
 if (method == 'optical_status') return {status:'success',actor_state:'enabled',
  desired_enabled:optical,tx_enabled:optical,hardware_ready:true,cleanup_pending:false};
},disconnect:function(){}}; }
function dispatch(command) {
 assert(command[0] == '/usr/libexec/fttr-zte-mesh/recover' && command[1] == 'fttr1');
 assert(command[2] == fs[stats + 'rx_bytes']);
 runs++;
}
'''
checks = r'''
fs['/tmp/sysinfo/board_name']='h3c,hm2004-du';
fs[sys+'brport/state']='3';
for (let i=1;i<=4;i++) fs['/sys/class/net/fttr'+i+'/carrier']=i==1?'1':'0';

function trace(mode) {
 sample=null;
 let before=runs;
 for (let i=0;i<=6;i++) {
  const n=mode=='idle'?0:int(i*2/3);
  fs[stats + 'rx_packets']=''+(500+n);
  fs[stats + 'rx_bytes']=''+(8096538409+n*89+(mode=='data' && i>=3?1500:0));
  fs[stats + 'tx_packets']=''+(600+(mode=='no_tx'?0:i));
  if (mode=='generation' && i==3) node.detail.business.generation++;
  if (mode=='gap' && i==3) clock+=100;
  guard(config,{running:run},'br-lan');
  assert(i==6 || runs==before,'early recovery');
  clock+=20;
 }
 return runs-before;
}

for (let mode in ['idle','data','no_tx','generation','gap']) assert(!trace(mode),mode);
enabled='0'; assert(!trace(),'opt out'); enabled=null;
run=false; assert(!trace(),'stopped controller'); run=true;
optical=false; assert(!trace(),'disabled optical TX'); optical=true;
observed.nodes=[{seen:now}]; assert(!trace(),'fresh Mesh evidence'); observed.nodes=[];
observed.timestamp=now-60; assert(!trace(),'observer stale'); observed.timestamp=now;
push(topology.nodes,node); assert(!trace(),'multiple ONUs'); pop(topology.nodes);
fs['/sys/class/net/fttr2/carrier']='1'; assert(!trace(),'second port'); fs['/sys/class/net/fttr2/carrier']='0';
node.detail.registration='o2'; assert(!trace(),'unregistered'); node.detail.registration='o5_operation';
node.detail.business.phase='configuring'; assert(!trace(),'provisioning'); node.detail.business.phase='verified';
node.detail.model='other'; assert(!trace(),'other model'); node.detail.model='G1612';
fs['/tmp/fttr-zte-mesh-op-ZTEG00000001.json']=sprintf('%J',{started:now});
assert(!trace(),'push in progress'); delete fs['/tmp/fttr-zte-mesh-op-ZTEG00000001.json'];
writable=false; assert(!trace(),'cannot persist cooldown'); writable=true;
assert(!runs && !fs[marker],'unwanted retry');
assert(trace()==1,'observed heartbeat stall');
assert(!trace(),'short cooldown');
clock+=300; assert(trace()==1,'retry');
clock+=300; assert(!trace(),'hourly limit');
clock+=3600; assert(trace()==1,'rolling window');
print('PASS: G1612 stall, bridge and controller checks, rate limit and opt-out\n');
'''
pathlib.Path(sys.argv[1]).write_text("'use strict';\n"+fixtures+source+checks)
