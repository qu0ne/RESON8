import re, subprocess, json, os
import os
T=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))+'/'
base='''/* stubs for the Kitten Rack side, for tools/w8_ordercheck.c only. Written from the compiler's complaints, not from the drivers. */
#define AX_POOL
#define AX_VERSION "v0.1.0"
#define FELUCCA_UAC 0
#define RING_PUBLISH() ((void)0)
#define FL_FAR(x) (x)
#define FL_JEDEC_OK(x) ((x) != 0)
static long fl_jedec_ram(void);
typedef struct { uint32_t vec, pc, emu, rets, sp, uptime_ms, a0, a1, a2, a3; } fm1_crash_t;
#define FM1_NCOL 11u
static const int8_t FM1_KEYMAP[5][FM1_NCOL];
static uint8_t fm1_led_dim[FM1_NCOL];
'''
state={'defs':[], 'structs':{}, 'arrays':set(), 'ptrs':set(), 'seen':{'FL_FAR','FL_JEDEC_OK','fl_jedec_ram','FM1_NCOL','FM1_KEYMAP','fm1_led_dim'}}
def build():
    s=base
    for d in state['defs']: s+=d+'\n'
    for v,ms in state['structs'].items():
        mem=' '.join(f'uint32_t {x};' for x in sorted(ms))
        if v in state['ptrs']: s+=f"static struct {{ {mem} }} {v}_s; static struct {{ {mem} }} *{v} = (void *)&{v}_s;\n"
        else: s+=f"static volatile struct {{ {mem} }} {v};\n"
    for v in state['arrays']: s+=f"static uint32_t {v}[256];\n"
    return s
def define(n,line):
    state['seen'].add(n)
for it in range(80):
    open(T+'tools/ordercheck_stubs.h','w').write(build())
    r=subprocess.run(['gcc','-ffreestanding','-fsyntax-only','-std=gnu11','-w','-I'+T+'firmware/src','-I'+T+'tools',T+'tools/w8_ordercheck.c'],capture_output=True,text=True,cwd=T)
    errs=[l for l in r.stderr.splitlines() if ': error:' in l]
    if not errs: print("NO ERRORS after",it,"rounds"); break
    changed=False
    for l in errs:
        parts=l.split(':'); f=parts[0]; ln=int(parts[1]); col=int(parts[2])
        try: src=open(f if f.startswith('/') else T+f).read().splitlines()[ln-1]
        except Exception: src=''
        m=re.search(r"['‘](\w+)['’] undeclared",l)
        if m and m.group(1) not in state['seen']:
            n=m.group(1); after=src[col-1+len(n):col+len(n)]
            if n.isupper() or n.startswith('FM1_'): state['defs'].append(f"#define {n} 1u")
            elif after=='(': state['defs'].append(f"static long {n}();")
            else: state['defs'].append(f"static volatile uint32_t {n};")
            state['seen'].add(n); changed=True; continue
        m=re.search(r"implicit declaration of function ['‘](\w+)['’]",l)
        if m and m.group(1) not in state['seen']:
            state['defs'].append(f"static long {m.group(1)}();"); state['seen'].add(m.group(1)); changed=True; continue
        m=re.search(r"request for member ['‘](\w+)['’] in something not a structure",l)
        if m:
            mem=m.group(1)
            for mm in re.finditer(r'(\w+)(?:\[[^\]]*\])?\s*(\.|->)\s*'+mem+r'\b',src):
                v=mm.group(1)
                if v in ('P','ui','S','rq'): continue
                # the variable was stubbed as a plain integer: remove that stub
                state['defs']=[d for d in state['defs'] if not re.match(rf'static volatile uint32_t {v};',d)]
                if mm.group(2)=='->': state['ptrs'].add(v)
                if mem not in state['structs'].setdefault(v,set()): state['structs'][v].add(mem); changed=True
            continue
        m=re.search(r"subscripted value is neither array",l)
        if m:
            for mm in re.finditer(r'(\w+)\[',src):
                v=mm.group(1)
                if v in state['seen'] and v not in state['arrays'] and v not in state['structs']:
                    state['defs']=[d for d in state['defs'] if not re.match(rf'static volatile uint32_t {v};',d)]
                    state['arrays'].add(v); changed=True
            continue
        m=re.search(r"called object is not a function",l)
        if m:
            for mm in re.finditer(r'(\w+)\(',src):
                v=mm.group(1)
                if any(d==f"static volatile uint32_t {v};" for d in state['defs']):
                    state['defs']=[d if d!=f"static volatile uint32_t {v};" else f"static long {v}();" for d in state['defs']]; changed=True
            continue
    if not changed:
        print("STUCK at round",it,"; remaining errors:")
        for l in errs[:30]: print(l.replace(T,''))
        break
else: print("did not converge")
open(T+'tools/ordercheck_stubs.h','w').write(build())
