#!/usr/bin/env python3
"""Optional independent development oracle. Never imported by Ergaster runtime."""
import math, os, random, re, subprocess, json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
DIR=ROOT/'build/ngspice-comparison'
DIR.mkdir(parents=True,exist_ok=True)
NG=ROOT/'.local/validation/ngspice/root/usr/bin/ngspice'
LAB=ROOT/'build/release/labctl'
if not NG.exists():
    raise SystemExit('Optional ngspice oracle unavailable; see docs/DEPENDENCIES.md (not a PASS).')
class Circuit:
    def __init__(self): self.next=1; self.lines=[]
    def net(self,name,ground=False):
        id=self.next;self.next+=1;self.lines.append(f'e.net {name}'+(' ground' if ground else ''));return id
    def device(self,kind,name,value,a,b):
        id=self.next;self.next+=3;self.lines += [f'e.device {kind} {name} {value:.17g}',f'e.connect {id} 0 {a}',f'e.connect {id} 1 {b}'];return id
    def compare(self,name,nodes,duration=None,tolerance=1e-7,method="trap",max_dt=1e-5,rtol=1e-6,absolute=None):
        net=DIR/f'{name}.cir'; net.unlink(missing_ok=True)
        script=DIR/f'{name}.labscript'
        script.write_text('\n'.join(self.lines+[f'e.configure {method} 1e-12 {max_dt:.17g} {rtol:.17g}'+(' '+absolute if absolute else ''),f'e.spice.export {net}', f'e.transient {duration}' if duration else 'e.dc'])+'\n')
        lab=subprocess.run([str(LAB),'--script',str(script)],cwd=ROOT,text=True,capture_output=True)
        (DIR/f'{name}.lab.log').write_text(lab.stdout+lab.stderr)
        lab.check_returncode()
        actual={int(k):float(v) for k,v in re.findall(r'net (\d+) V=([^\s]+)',lab.stdout)}
        output=DIR/f'{name}.dat'
        control=['.options reltol=1e-9 abstol=1e-12 vntol=1e-10','.control','set numdgt=15','set noaskquit',f'tran {min(max_dt/10,duration/1000):.17g} {duration} 0 {min(max_dt/10,duration/1000):.17g} uic' if duration else 'op',f'wrdata {output} '+' '.join(f'v(n{n})' for n in nodes),'quit','.endc','.end']
        text=net.read_text();net.write_text(text.rsplit('.end',1)[0]+'\n'.join(control)+'\n')
        oracle=subprocess.run([str(NG),'-n','-b',str(net)],cwd=DIR,text=True,capture_output=True,check=True,env={**os.environ,'TMPDIR':str(ROOT/'tmp')})
        (DIR/f'{name}.ng.log').write_text(oracle.stdout+oracle.stderr)
        rows=output.read_text().splitlines();values=list(map(float,rows[-1].split()))
        errors=[abs(actual[n]-values[2*i+1]) for i,n in enumerate(nodes)]
        for i,n in enumerate(nodes):
            if errors[i]>tolerance*max(1,abs(values[2*i+1])):
                raise AssertionError(f'{name} node {n}: Ergaster={actual[n]} ngspice={values[2*i+1]} error={errors[i]}')
        return max(errors)
rng=random.Random(41042);maximum=0
for trial in range(32):
    c=Circuit();g=c.net('Ground',True);nodes=[c.net(f'N{i}') for i in range(8)]
    c.device('voltage','V',rng.uniform(-15,15),nodes[0],g)
    for i in range(8):c.device('resistor',f'Rsh{i}',rng.uniform(100,10000),nodes[i],g)
    for i in range(20):
        a,b=rng.sample(nodes,2);c.device('resistor',f'R{i}',rng.uniform(100,10000),a,b)
    maximum=max(maximum,c.compare(f'linear-{trial:02}',nodes))
print(f'32 seeded resistor networks: max absolute node error {maximum:.9g} V')
for kind in ('RC','RL','RLC','diode','PWM'):
    c=Circuit();g=c.net('Ground',True);src=c.net('Input');out=c.net('Output');v=c.device('voltage','V1',5 if kind!='diode' else 1,src,g)
    if kind=='RC':c.device('resistor','R1',1000,src,out);c.device('capacitor','C1',1e-6,out,g);duration=.001
    elif kind=='RL':c.device('resistor','R1',10,src,out);c.device('inductor','L1',.01,out,g);duration=.001
    elif kind=='RLC':
        mid=c.net('Mid');c.device('resistor','R1',10,src,mid);c.device('inductor','L1',.01,mid,out);c.device('capacitor','C1',1e-6,out,g);duration=.0002
    elif kind=='diode':c.device('resistor','R1',1000,src,out);c.device('diode','D1',1e-12,out,g);duration=None
    else:
        c.lines.append(f'e.wave {v} pulse 0 5 0.0001 0.0003 0.001 0.00001');c.device('resistor','R1',100,src,out);c.device('capacitor','C1',1e-6,out,g);duration=.0018
    err=c.compare(kind,[out],duration,tolerance=3e-4 if duration else 1e-6)
    print(f'{kind}: endpoint node error {err:.9g} V')
records=[]
# Direct sparse MNA selected at 512+ unknowns; known resistor/diode families.
for n,diodes in ((100,False),(520,False),(80,True)):
    c=Circuit();g=c.net('G',True);v=c.net('V');c.device('voltage','Drive',3,v,g);nodes=[]
    for i in range(n):
        node=c.net(f'N{i}');nodes.append(node);c.device('resistor',f'R{i}',1000*(1+i%7),v,node)
        c.device('diode' if diodes else 'resistor',f'D{i}' if diodes else f'G{i}',1e-12 if diodes else 2000,node,g)
    error=c.compare(f'large-{n}-{diodes}',nodes,tolerance=2e-7)
    records.append(dict(case=f'large-{n}-{diodes}',maximum_V=error));print(records[-1],flush=True)
# A 10,000:1 RC timescale separation, lightly damped RLC, and pulse event crossing.
# RMS is over independent time samples, not over only the final endpoint.
for family in ('stiffRC','RLC','pulse'):
  for method in ('be','trap','bdf2'):
    errors=[]
    for index,duration in enumerate((1e-5,3e-5,1e-4,3e-4,1e-3)):
      c=Circuit();g=c.net('G',True);a=c.net('Drive');b=c.net('Out');v=c.device('voltage','V',1,a,g)
      if family=='stiffRC':
        fast=c.net('Fast');c.device('resistor','Rf',1,a,fast);c.device('capacitor','Cf',1e-7,fast,g);c.device('resistor','Rs',1000,a,b);c.device('capacitor','Cs',1e-6,b,g);nodes=[b,fast]
      elif family=='RLC':
        mid=c.net('Mid');c.device('resistor','R',1,a,mid);c.device('inductor','L',.001,mid,b);c.device('capacitor','C',1e-6,b,g);nodes=[b]
      else:
        c.lines.append(f'e.wave {v} pulse 0 1 0.00002 0.00004 0.00012 0.000002');c.device('resistor','R',100,a,b);c.device('capacitor','C',1e-7,b,g);nodes=[b]
      errors.append(c.compare(f'{family}-{method}-{index}',nodes,duration,tolerance=8e-4,method=method,max_dt=1e-5,rtol=1e-9 if method=='be' and family=='RLC' else 1e-6,absolute='1e-10 1e-12' if family!='pulse' else '1e-8 1e-10'))
    record=dict(case=family,method=method,max_V=max(errors),rms_sample_max_V=math.sqrt(sum(e*e for e in errors)/len(errors)));records.append(record);print(record,flush=True)
(DIR/'phase11-summary.json').write_text(json.dumps(records,indent=2)+'\n')
print('PASS optional ngspice 42 oracle: 85 circuits/time samples; no production dependency')
