#!/usr/bin/env python3
"""Worst-case stack and memory reserve of the Release firmware (local, no CI).

Builds the Release configuration once more in build/StackUsage with
-fcallgraph-info=su (GCC writes the frame size of every function and its
direct calls), then walks the call graph from main() and from every interrupt
handler. Library functions without call-graph data get their frame from the
disassembly (push/sub sp/vpush of the prologue).

Indirect calls are the honest gap of such an analysis. Known function
pointers are resolved by the source line of the call site (LBM's
HandlerCallbacks->X, the UTIL timer callbacks); every other indirect call is
listed with the stack in use where it happens, so the remaining headroom for
its unknown target is visible.

    python3 stm32_node/tests/sim/stack_report.py [--no-build]
"""
from collections import defaultdict
from pathlib import Path
import argparse
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / 'build/StackUsage'
ELF = BUILD / 'LoRaWAN_End_Node_LBM.elf'
STACK_BYTES = 0x1000          # _Min_Stack_Size in STM32WLE5XX_FLASH.ld
EXC_FRAME = 32                # Cortex-M4 without FPU: r0-r3, r12, lr, pc, xPSR
FOCUS = ['Nvm_Write', 'Nvm_Init']

NODE = re.compile(r'node: \{ title: "([^"]+)" label: "([^"]+)"')
EDGE = re.compile(r'edge: \{ sourcename: "([^"]+)" targetname: "([^"]+)" label: "([^"]+)"')


def build():
    subprocess.run(['cmake', '-S', str(ROOT), '-B', str(BUILD), '-G', 'Ninja',
                    f'-DCMAKE_TOOLCHAIN_FILE={ROOT}/cmake/gcc-arm-none-eabi.cmake',
                    '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_C_FLAGS=-fcallgraph-info=su'],
                   check=True, stdout=subprocess.DEVNULL)
    subprocess.run(['cmake', '--build', str(BUILD)], check=True, stdout=subprocess.DEVNULL)


def short(title):
    return title.rsplit(':', 1)[-1] if '/' in title else title


def load_graph():
    frame, qual, where = {}, {}, {}
    edges = defaultdict(list)          # caller -> [(callee title, site)]
    for ci in BUILD.rglob('*.ci'):
        for line in ci.read_text(errors='replace').splitlines():
            m = NODE.match(line)
            if m:
                title, label = m.groups()
                parts = label.split('\\n')
                if len(parts) >= 3:
                    b = re.match(r'(\d+) bytes \(([^)]+)\)', parts[2])
                    if b:
                        frame[title] = int(b.group(1))
                        qual[title] = b.group(2)
                        where[title] = parts[1]
                continue
            m = EDGE.match(line)
            if m:
                edges[m.group(1)].append((m.group(2), m.group(3)))
    # Global names resolve to their defining node. GCC titles a __weak
    # definition with its file; a strong definition elsewhere overrides it.
    glob = {t: t for t in frame if '/' not in t}
    for t in list(frame):
        if '/' in t and short(t) in glob and '/Drivers/' in t:
            glob[t] = short(t)
    return frame, qual, where, edges, glob


def asm_frames():
    """Prologue size of every function in the ELF (for code without .ci)."""
    out = subprocess.run(['arm-none-eabi-objdump', '-d', '--no-show-raw-insn', str(ELF)],
                         capture_output=True, text=True, check=True).stdout
    frames, cur, seen = {}, None, 0
    for line in out.splitlines():
        m = re.match(r'^[0-9a-f]+ <([^>]+)>:', line)
        if m:
            cur, seen = m.group(1), 0
            frames[cur] = 0
            continue
        if cur is None or seen > 8:
            continue
        seen += 1
        ins = line.split('\t')[-1].strip() if '\t' in line else ''
        p = re.match(r'(push|stmdb\s+sp!,)\s*\{([^}]*)\}', ins.replace('.w', ''))
        if p:
            frames[cur] += 4 * len(p.group(2).split(','))
        s = re.match(r'sub(?:\.w)?\s+sp,\s*(?:sp,\s*)?#(\d+)', ins)
        if s:
            frames[cur] += int(s.group(1))
        v = re.match(r'vpush\s*\{([^}]*)\}', ins)
        if v:
            frames[cur] += 8 * len(v.group(1).split(','))
    return frames


def source_line(site):
    m = re.match(r'(.+):(\d+):\d+$', site)
    if not m:
        return ''
    try:
        return Path(m.group(1)).read_text(errors='replace').splitlines()[int(m.group(2)) - 1].strip()
    except (OSError, IndexError):
        return ''


def timer_callbacks(frame):
    """Callbacks handed to UTIL_TIMER_Create anywhere in the sources."""
    names = set()
    for src in list((ROOT / 'Core/Src').glob('*.c')) + list((ROOT / 'LoRaWAN').rglob('*.c')) + \
            list((ROOT / 'Middlewares').rglob('*.c')) + list((ROOT / 'Drivers/BSP').rglob('*.c')):
        for m in re.finditer(r'UTIL_TIMER_Create\s*\(([^;]*?)\)\s*;', src.read_text(errors='replace'), re.S):
            args = [a.strip() for a in m.group(1).split(',')]
            if len(args) >= 4:
                names.add(re.sub(r'[()&\s]', '', args[3]))
    return names


SRC_DIRS = ['Core/Src', 'LoRaWAN', 'Middlewares', 'Utilities', 'Drivers/BSP']


def pointer_assignments(known):
    """name of a pointer variable/member -> functions assigned to it anywhere
    (x = f; *x = f; .x = f; x = &f; array initialisers x[] = { f, g })."""
    out = defaultdict(set)
    for d in SRC_DIRS:
        for src in (ROOT / d).rglob('*.[ch]'):
            text = src.read_text(errors='replace')
            for m in re.finditer(r'(?:\*|\.|->|\b)(\w+)\s*(?:\[[^\]]*\])?\s*=\s*\(?\s*&?\s*(\w+)\s*\)?\s*[;,}]', text):
                if m.group(2) in known:
                    out[m.group(1)].add(m.group(2))
            for m in re.finditer(r'(\w+)\s*\[[^\]]*\]\s*=\s*\{([^}]*)\}', text):
                for f in re.findall(r'\w+', m.group(2)):
                    if f in known:
                        out[m.group(1)].add(f)
            # struct initialisers by position: const T name = { f1, f2, ... };
            for m in re.finditer(r'(\w+)\s+(\w+)\s*=\s*\{([^{}]*)\}\s*;', text):
                funcs = [f.strip().lstrip('&') for f in m.group(3).split(',')]
                if funcs and all(f in known or f in ('NULL', '0', '') for f in funcs):
                    out[m.group(2) + '[]'].update(f for f in funcs if f in known)
            # static T (*name[N])(args) = { f, g, ... };
            for m in re.finditer(r'\(\s*\*\s*(\w+)\s*\[[^\]]*\]\s*\)\s*\([^)]*\)\s*=\s*\{([^}]*)\}', text):
                out[m.group(1)].update(f for f in re.findall(r'\w+', m.group(2)) if f in known)
            # rp_hook_init(rp, id, (cast) callback, ...)
            for m in re.finditer(r'rp_hook_init\s*\(([^;]*);', text):
                out['hook_callbacks'].update(f for f in re.findall(r'\w+', m.group(1)) if f in known and f != 'rp_hook_init')
            # TimerInit(&t, cb) of the LBM radio planner
            for m in re.finditer(r'TimerInit\s*\(\s*&?\w+\s*,\s*(\w+)\s*\)', text):
                if m.group(1) in known:
                    out['Callback'].add(m.group(1))
    # Pointers handed through parameters (source of each alias in the comment):
    alias = {
        'supervisor_on_launch_func': 'on_launch_callback',    # *_services_init(..., &on_launch, ...)
        'supervisor_on_update_func': 'on_update_callback',
        'downlink_services_callback': 'downlink_callback',
    }
    for a, b in alias.items():
        out[a] |= out.get(b, set())
    out['app_callback'] |= {'EventCallback'}               # smtc_modem.c: modem_context_init_light(EventCallback)
    out['push_callback'] |= {'modem_downlink_callback'}    # modem_core.c: lorawan_api_init(..., modem_downlink_callback)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--no-build', action='store_true')
    args = ap.parse_args()
    if not args.no_build:
        build()
    frame, qual, where, edges, glob = load_graph()
    asm = asm_frames()
    by_short = defaultdict(list)
    for t in frame:
        by_short[short(t)].append(t)

    callbacks_struct = {'EventCallback', 'RestoreContext', 'StoreContext', 'GetRandomValue',
                        'GetBatteryLevel', 'GetTemperatureLevel', 'SystemReset'}
    lora_app = [t for t in frame if t.endswith('lora_app.c:' + short(t))]
    timer_cbs = timer_callbacks(frame)
    known = set(by_short)
    assigned = pointer_assignments(known)
    drivers = {}
    for src in [ROOT / 'Core/Src/timer_if.c', ROOT / 'Core/Src/sys_app.c', ROOT / 'Core/Src/stm32_lpm_if.c',
                ROOT / 'Core/Src/usart_if.c']:
        text = src.read_text(errors='replace')
        for m in re.finditer(r'(\w+)\s+(UTIL_\w+Driver)\s*=\s*\{([^}]*)\}', text):
            drivers[m.group(2)] = (m.group(1), [f.strip() for f in m.group(3).split(',') if f.strip()])
    hdr = {'UTIL_TimerDriver': ROOT / 'Utilities/timer/stm32_timer.h',
           'UTIL_SYSTIMDriver': ROOT / 'Utilities/misc/stm32_systime.h',
           'UTIL_PowerDriver': ROOT / 'Utilities/lpm/tiny_lpm/stm32_lpm.h',
           'UTIL_TraceDriver': ROOT / 'Utilities/trace/adv_trace/stm32_adv_trace.h'}

    def driver_member(var, member):
        """Positional struct initialiser: the field order of the typedef."""
        h = hdr.get(var)
        if var not in drivers or not h or not h.exists():
            return []
        typ, funcs = drivers[var]
        htext = h.read_text(errors='replace')
        block = re.search(r'typedef\s+struct\s*\w*\s*\{([^}]*)\}\s*' + re.escape(typ) + r'\s*;', htext) or \
            re.search(r'struct\s+' + re.escape(typ) + r'\s*\{([^}]*)\}', htext)
        if not block:
            return []
        fields = re.findall(r'\(\s*\*\s*(\w+)\s*\)', block.group(1))
        for i, f in enumerate(fields):
            if f == member and i < len(funcs):
                return [funcs[i]]
        return []
    resolved_sites, unresolved_sites = {}, []

    def targets_of(caller):
        out = []
        for callee, site in edges.get(caller, []):
            if callee != '__indirect_call':
                out.append(glob.get(callee, callee))
                continue
            text = source_line(site)
            m = re.search(r'HandlerCallbacks->(\w+)', text)
            if m and m.group(1) in callbacks_struct:
                tgt = [t for t in lora_app if short(t) == m.group(1)]
                resolved_sites[site] = (text, [short(t) for t in tgt])
                out += tgt
            elif re.search(r'->Callback\s*\(', text) and 'stm32_timer.c' in site:
                tgt = [t for n in timer_cbs | assigned.get('Callback', set()) for t in by_short.get(n, [])]
                resolved_sites[site] = (text, sorted({short(t) for t in tgt}))
                out += tgt
            else:
                names = []
                d = re.search(r'radio->driver\.(\w+)\s*\(', text)
                r = re.search(r'radio->ralf_drv\.(\w+)\s*\(', text)
                g = re.search(r'(UTIL_\w+Driver)\.(\w+)\s*\(', text)
                if d:
                    names = ['ral_sx126x_' + d.group(1)]
                elif r:
                    names = ['ralf_sx126x_' + r.group(1)]
                elif text.strip().startswith('RadioOnDioIrqCb') or 'RadioOnDioIrqCb(' in text:
                    names = sorted(assigned.get('dioIrq', set())) or ['rp_radio_irq_callback']
                elif g:
                    names = driver_member(g.group(1), g.group(2))
                else:
                    for c in re.findall(r'\w+', text):
                        cand = assigned.get(c, set()) | assigned.get(c + '[]', set())
                        if cand and c not in ('status', 'return', 'rp', 'id'):
                            names = sorted(cand)
                            break
                tgt = [t for n in names for t in by_short.get(n, [])]
                if tgt:
                    resolved_sites[site] = (text, sorted({short(t) for t in tgt}))
                    out += tgt
                else:
                    unresolved_sites.append((caller, site, text))
        return out

    memo, unknown, recursion = {}, set(), set()

    def depth(fn, stack=()):
        if fn in memo:
            return memo[fn]
        if fn in stack:
            recursion.add(' -> '.join(short(s) for s in stack[stack.index(fn):]) + ' -> ' + short(fn))
            return 0, [fn]
        own = frame.get(fn)
        if own is None:
            own = asm.get(short(fn))
            if own is None:
                unknown.add(short(fn))
                own = 0
        best, path = 0, []
        for t in targets_of(fn):
            d, p = depth(t, stack + (fn,))
            if d > best:
                best, path = d, p
        memo[fn] = (own + best, [fn] + path)
        return memo[fn]

    def show(path):
        return ' -> '.join(f'{short(p)}({frame.get(p, asm.get(short(p), 0))})' for p in path)

    print(f'Stack: {STACK_BYTES} bytes reserved (_Min_Stack_Size)\n')
    main_fn = glob['main']
    d_main, p_main = depth(main_fn)
    # Reset_Handler is assembly: SystemInit, __libc_init_array, then main with an empty stack.
    print(f'main(): worst chain {d_main} bytes (every compiled path, also LBM services this station never starts)\n'
          f'  {show(p_main)}\n')
    unused = re.compile(r'^(lfu_|stream_|file_upload|test_mode|manage_test_mode|smtc_modem_test|modem_test|lorawan_certification|'
                        r'relay|cloud_dm|dm_|class_b|lr1mac_class_b|lr1mac_class_c|smtc_beacon|smtc_ping_slot|'
                        r'store_and_forward|almanac|alc_sync|fuota|frag|smtc_lbt|smtc_lora_cad|manage_csma|'
                        r'manage_lbt|lorawan_multicast|smtc_multicast)')
    saved = dict(memo)
    memo.clear()
    for t in frame:
        if unused.match(short(t)):
            memo[t] = (0, [t])
    d_app, p_app = depth(main_fn)
    print(f'main(): worst chain {d_app} bytes without the LBM services the application never starts '
          f'(LFU, stream, test mode, certification, relay, class B/C, store and forward, LBT/CSMA)\n  {show(p_app)}\n')
    memo.clear()
    memo.update(saved)

    vector = set(re.findall(r'\.word\s+(\w+_Handler|\w+_IRQHandler)',
                            (ROOT / 'startup_stm32wle5xx.s').read_text()))
    handlers = sorted(glob[n] for n in vector if n in glob)
    prio = {}
    for src in (ROOT / 'Core/Src').glob('*.c'):
        for m in re.finditer(r'HAL_NVIC_SetPriority\((\w+)_IRQn,\s*(\d+)', src.read_text()):
            prio[m.group(1)] = int(m.group(2))
    rows = []
    for h in handlers:
        d, p = depth(h)
        name = short(h)
        key = name.replace('_IRQHandler', '').replace('_Handler', '')
        rows.append((d, name, prio.get(key, -1 if key in ('NMI', 'HardFault', 'MemManage', 'BusFault', 'UsageFault') else None), p))
    rows.sort(reverse=True)
    print('Interrupt handlers (frame chain, + 32 bytes hardware stacking each):')
    for d, name, pr, p in rows[:14]:
        if d == 0:
            continue
        print(f'  {d:5} B  prio {pr if pr is not None else "?":>2}  {name}: {show(p)}')
    # Nesting: one handler per preemption level; equal levels do not nest.
    levels = {}
    for d, name, pr, p in rows:
        if pr is None:
            continue
        if pr not in levels or d > levels[pr][0]:
            levels[pr] = (d, name)
    irq = sum(d + EXC_FRAME for d, _ in levels.values())
    print(f'\nNesting: deepest handler per priority level '
          f'({", ".join(f"{k}:{v[1]}" for k, v in sorted(levels.items()))}) adds {irq} bytes incl. stacking')
    for label, d in (('every compiled path', d_main), ('paths this application can take', d_app)):
        print(f'  {label}: {d + irq} of {STACK_BYTES} bytes, reserve {STACK_BYTES - d - irq} bytes')

    print('\nNVM entry points:')
    callers = defaultdict(set)
    for fn in list(frame):
        for t in targets_of(fn):
            callers[t].add(fn)
    for name in FOCUS:
        for t in by_short.get(name, []):
            print(f'  {name}: own frame {frame[t]} bytes ({qual[t]}), subtree {depth(t)[0]} bytes')
            # deepest chain from main that reaches it
            best = None

            def up(fn, seen, acc):
                nonlocal best
                if fn == main_fn or not callers[fn]:
                    if best is None or acc > best[0]:
                        best = (acc, seen)
                    return
                for c in callers[fn]:
                    if c in seen or len(seen) > 30:
                        continue
                    up(c, seen + [c], acc + frame.get(c, 0))
            up(t, [t], depth(t)[0])
            if best:
                chain = list(reversed(best[1]))
                root = short(chain[0])
                print(f'    deepest caller chain ({root} as root): {best[0]} bytes: {show(chain)}')
            irq = [short(h) for h in handlers if t in reach(h, targets_of)]
            print(f'    reachable from interrupt handlers: {", ".join(irq) if irq else "none"}')

    print('\nIndirect calls resolved by their source line:')
    for site, (text, tgt) in sorted(resolved_sites.items()):
        print(f'  {Path(site).name}: {text[:70]}  -> {", ".join(tgt[:8])}{" ..." if len(tgt) > 8 else ""}')
    print('\nIndirect calls NOT resolved (target unknown to this analysis):')
    seen = set()
    for caller, site, text in unresolved_sites:
        if site in seen:
            continue
        seen.add(site)
        print(f'  {short(caller)} at {Path(site).name}: {text[:80]}')
    if recursion:
        print('\nRecursion (counted once):')
        for r in sorted(recursion):
            print('  ' + r)
    dyn = [short(t) for t, q in qual.items() if q != 'static']
    if dyn:
        print('\nFunctions with dynamic frames (alloca/VLA): ' + ', '.join(sorted(dyn)))
    print('\nWithout call-graph data (assembly or library; prologue from the disassembly, 0 if none found): ' +
          ', '.join(sorted(u for u in unknown if u not in ('__indirect_call',)))[:900])

    size = subprocess.run(['arm-none-eabi-size', '-A', str(ELF)], capture_output=True, text=True, check=True).stdout
    sec = {m.group(1): int(m.group(2)) for m in re.finditer(r'^(\.\S+)\s+(\d+)', size, re.M)}
    flash = sec.get('.isr_vector', 0) + sec.get('.text', 0) + sec.get('.rodata', 0) + sec.get('.ARM', 0) + \
        sec.get('.init_array', 0) + sec.get('.fini_array', 0) + sec.get('.preinit_array', 0) + sec.get('.data', 0)
    ram_static = sec.get('.data', 0) + sec.get('.bss', 0)
    print(f'\nFlash: {flash} of {248 * 1024} bytes (application limit), reserve {248 * 1024 - flash}')
    print(f'RAM1:  .data+.bss {ram_static}, heap 0x200, stack 0x1000 -> {ram_static + 0x1200} of 32768 bytes, '
          f'reserve {32768 - ram_static - 0x1200}')
    return 0


def reach(fn, targets_of, seen=None):
    seen = set() if seen is None else seen
    if fn in seen:
        return seen
    seen.add(fn)
    for t in targets_of(fn):
        reach(t, targets_of, seen)
    return seen


if __name__ == '__main__':
    sys.exit(main())
