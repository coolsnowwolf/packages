#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
import json, os, pathlib, subprocess, tempfile
here=pathlib.Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as tmp:
 out=pathlib.Path(tmp)/'topology-test'
 subprocess.run([os.environ.get('CC','cc'),'-std=c11','-D_DEFAULT_SOURCE','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-g',str(here/'topology-test.c'),'-o',str(out)],check=True)
 report=json.loads(subprocess.check_output([str(out)]))
 node=report['nodes'][0]
 assert node['serial']=='ZTEG00000001'
 assert node['bss']==[{'band':'2g','ssid':'N"24'},{'band':'5g','ssid':'N5G'}]
print('PASS: valid serial/BSS join, JSON escaping, every truncated prefix, invalid identity, CMDU type, fragmentation and oversized SSID')
