#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Generate a side-effect-free ucode test for use with the target ucode runtime."""
import pathlib,re,sys
source=(pathlib.Path(__file__).resolve().parents[1]/'files/fttr.zte-mesh').read_text()
source=re.sub(r'^import[^\n]+\n','',source,flags=re.M)
source=source[:source.rindex("return { 'fttr.zte-mesh':")]
fixtures=r'''
let now = time(), calls = 0, fail_write = false, fail_system = false;
let config = { 'fttr_zte_mesh.main.enabled':'1', 'fttr_zte_mesh.main.follow_root':'1', 'zte_mesh.main.enabled':'1', 'zte_mesh.main.bridge':'br-lan' };
let observed = {timestamp:now,nodes:[
 {serial:'ZTEG00000001',mac:'02:00:00:00:00:01',seen:now,bss:[{band:'2g',ssid:'A24'},{band:'5g',ssid:'A5'}]},
 {serial:'ZTEG00000002',mac:'02:00:00:00:00:02',seen:now,bss:[{band:'2g',ssid:'A24'},{band:'5g',ssid:'A5'}]}
]};
let controller={running:true,nodes:[{mac:'02:00:00:00:00:01',zte:true,online:true},{mac:'02:00:00:00:00:02',zte:true,online:true}]};
let topology={nodes:[{detail:{serial_number:'ZTEG00000001',vendor:'ZTEG',registration:'o5_operation'}},{detail:{serial_number:'ZTEG00000002',vendor:'ZTEG',registration:'o5_operation'}}]};
let files={};
function refresh() {
 files['/tmp/fttr-zte-mesh-bss.json']=sprintf('%J',observed);
 files['/var/run/zte-mesh/state.json']=sprintf('%J',controller);
 files['/tmp/dhcp.leases']=sprintf('%d 02:00:00:00:00:01 192.0.2.11 * x\n%d 02:00:00:00:00:02 192.0.2.12 * y\n',now+600,now+600);
}
function cursor() { return {
 get:function(c,s,k){return config[c+'.'+s+'.'+k];},
 get_first:function(){return '/tmp/dhcp.leases';},
 get_all:function(c,s){return {band:s};},
 foreach:function(c,t,cb){cb({device:'2g',mode:'ap',ssid:'A24',network:'lan',encryption:'none'});cb({device:'5g',mode:'ap',ssid:'A5',network:'lan',encryption:'none'});}
}; }
function readfile(p){return files[p];}
function writefile(p,s){if(fail_write)return false;files[p]=s;return length(s);}
function stat(p){return {mtime:now};}
function access(p){return true;}
function chmod(p,m){return true;}
function unlink(p){delete files[p];return true;}
function connect(){return {call:function(o,m,a){return topology;},disconnect:function(){}};}
function system(a){calls++;return fail_system?1:0;}
function check(ok,name){if(!ok)die('FAIL: '+name+'\n');print('PASS: '+name+'\n');}
refresh();
'''
tests=r'''
config['fttr_zte_mesh.main.enabled']='0';check(!status().available,'disabled integration does not override FTTR');config['fttr_zte_mesh.main.enabled']='1';
let s=status();check(length(s.routers)==2 && s.routers[0].ip=='192.0.2.11' && s.routers[1].ip=='192.0.2.12','distinct serial/MAC/lease mappings');
check(s.routers[0].sync=='mesh_name_match','fresh matching names');
observed.nodes[0].bss[0].ssid='changed';refresh();check(status().routers[0].sync=='mesh_drift','name mismatch is not success');observed.nodes[0].bss[0].ssid='A24';
observed.timestamp=now-1000;refresh();check(status().routers[0].sync=='mesh_waiting','stale snapshot is not success');observed.timestamp=now;
controller.running=false;refresh();check(status().routers[0].sync=='mesh_waiting','stopped controller is not success');controller.running=true;
push(observed.nodes,{serial:'ZTEG00000001',mac:'02:00:00:00:00:03',seen:now,bss:[]});refresh();check(length(status().routers)==1,'ambiguous serial rejected');pop(observed.nodes);refresh();
check(apply_all({args:{serials:['../invalid']}}).error=='invalid_device' && calls==0,'invalid action has no side effect');
let r=apply_all({args:{serials:['ZTEG00000001','ZTEG00000002']}});check(calls==1 && r.results.ZTEG00000001.started && r.results.ZTEG00000002.started,'one action for a two-ONU batch');
apply_all({args:{serials:['ZTEG00000001','ZTEG00000002']}});check(calls==1,'repeated inflight batch is deduplicated');
for(let id in ['ZTEG00000001','ZTEG00000002'])unlink('/tmp/fttr-zte-mesh-op-'+id+'.json');
fail_write=true;r=apply_all({args:{serials:['ZTEG00000001']}});check(r.error=='save_failed'&&calls==1,'write failure does not dispatch');fail_write=false;
fail_system=true;r=apply_all({args:{serials:['ZTEG00000001','ZTEG00000002']}});check(r.results.ZTEG00000001.error=='zte_mesh_sync_failed'&&!files['/tmp/fttr-zte-mesh-op-ZTEG00000001.json'],'failed dispatch clears pending marker');fail_system=false;
topology.nodes[1].detail.registration='offline';r=apply_all({args:{serials:['ZTEG00000002']}});check(r.results.ZTEG00000002.error=='device_offline','offline target rejected');
'''
path=pathlib.Path(sys.argv[1]);path.write_text(fixtures+source+tests)
