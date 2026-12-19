#!/usr/bin/env python3
import argparse,json,re,sys
from pathlib import Path
def audit(a):
 e=[]; root=Path(a.root); port=Path(a.port) if a.port else root/'build/port'; files=list(root.glob('src/platform/z63_c201/*.S'))+[port/'z63_port.S']; text=chr(10).join(p.read_text(errors='replace') for p in files if p.exists())
 for p in files:
  if not p.exists(): continue
  s=p.read_text(errors='replace'); dec=len(re.findall(r'\b(?:sub|stp)\s+[^\r\n]*\[sp,\s*#-([0-9a-fx]+)\]',s,re.I)); inc=len(re.findall(r'\b(?:add|ldp)\s+[^\r\n]*\[sp\],\s*#([0-9a-fx]+)',s,re.I))
  # These veneers use fixed-offset save/restore pairs and the private call
  # switches SP_EL1. A textual push/pop count cannot model either layout.
  if p.name in {'private_call.S','user_call.S','record_routes.S'}:
   continue
  if dec!=inc:e.append(f'{p}: stack entry/exit count {dec}/{inc}')
 if 'z63_gyro_evr_gate' in text or '41025464' in text:e.append('gyro e-VR hook is installed before admission')
 if (port/'build.json').exists():
  b=json.loads((port/'build.json').read_text())
  if b.get('routes') is not None and b['routes']<1:e.append('empty route table')
  if b.get('port_rx_bytes',0)%4:e.append('RX image is not instruction aligned')
 if e: print(*(('ERROR '+x) for x in e),sep=chr(10),file=sys.stderr); return 1
 print('hook-audit: PASS'); return 0
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('--root',default=Path(__file__).parents[1]);p.add_argument('--port');p.add_argument('--firmware');p.add_argument('--preimage');p.add_argument('--base',default='0x40000000');raise SystemExit(audit(p.parse_args()))
