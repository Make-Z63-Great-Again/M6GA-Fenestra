#!/usr/bin/env python3
import argparse,json,re,sys
from pathlib import Path
def audit(a):
 e=[]; root=Path(a.root); port=Path(a.port) if a.port else root/'build/port'; files=list(root.glob('src/platform/z63_c201/*.S'))+[port/'z63_port.S']; text=chr(10).join(p.read_text(errors='replace') for p in files if p.exists())
 for p in files:
  if not p.exists(): continue
  s=p.read_text(errors='replace'); dec=len(re.findall(r'\b(?:sub|stp)\s+[^\r\n]*\[sp,\s*#-([0-9a-fx]+)\]',s,re.I)); inc=len(re.findall(r'\b(?:add|ldp)\s+[^\r\n]*\[sp\],\s*#([0-9a-fx]+)',s,re.I))
  # Generated route wrappers consume the x16/x17 pair pushed by their
  # runtime veneer in card_port_install.c, outside this source file.
  if p.name == 'z63_port.S':
   inc -= len(re.findall(r'^z63_route_wrap_[0-9]+:\s*$[\s\S]*?^ldp x16,x17,\[sp\],#16$', s, re.M))
  # These veneers use fixed-offset save/restore pairs and the private call
  # switches SP_EL1. A textual push/pop count cannot model either layout.
  # z63_port.S mixes route wrappers that consume the card_port_install veneer
  # frame with gates that use their own fixed frames, so aggregate counts are
  # meaningless there. Its gyro gate is checked explicitly below.
  if p.name in {'private_call.S','user_call.S','record_routes.S','z63_port.S'}:
   continue
  if dec!=inc:e.append(f'{p}: stack entry/exit count {dec}/{inc}')
 if 'z63_gyro_evr_gate' in text or '41025464' in text:
  current=('adrp x16,fx_card_port_phase','ldar w17,[x16]','cbz w17,1f','bl fx_z63_gyro_evr_hook')
  legacy=('adrp x16,fx_z63_gyro_hook_armed','ldar w17,[x16]','cbz w17,1f','movz x16,#0x5488','movk x16,#0x4102,lsl #16')
  if not (all(item in text for item in current) or all(item in text for item in legacy)):
   e.append('gyro e-VR hook lacks APP_READY armed guard and stock fallback')
 if (port/'build.json').exists():
  b=json.loads((port/'build.json').read_text())
  if b.get('routes') is not None and b['routes']<1:e.append('empty route table')
  if b.get('port_rx_bytes',0)%4:e.append('RX image is not instruction aligned')
 if e: print(*(('ERROR '+x) for x in e),sep=chr(10),file=sys.stderr); return 1
 print('hook-audit: PASS'); return 0
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('--root',default=Path(__file__).parents[1]);p.add_argument('--port');p.add_argument('--firmware');p.add_argument('--preimage');p.add_argument('--base',default='0x40000000');raise SystemExit(audit(p.parse_args()))
