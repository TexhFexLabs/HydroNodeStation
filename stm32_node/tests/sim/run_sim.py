#!/usr/bin/env python3
"""Long-run simulation of the station firmware on the host (no hardware, no CI).

Compiles LoRaWAN/App/lora_app.c and the pure firmware modules unchanged
against the stand-ins in tests/sim and runs each scenario for years of
virtual time. Each boot is its own process, so a reset clears all RAM.

    python3 stm32_node/tests/sim/run_sim.py                 # all scenarios
    python3 stm32_node/tests/sim/run_sim.py --scenario radio --years 2
    python3 stm32_node/tests/sim/run_sim.py --quick         # short smoke run
"""
from pathlib import Path
import argparse
import concurrent.futures
import os
import subprocess
import sys
import tempfile
import time

SIM = Path(__file__).resolve().parent
ROOT = SIM.parents[1]
LBM = ROOT / 'Middlewares/Third_Party/LoRaWAN'

# (scenario, default years). Every one runs in its own process in parallel.
SCENARIOS = [('normal', 3), ('longrun', 6), ('dark', 1), ('dark-noopt', 0.5), ('sensors', 1),
             ('radio', 1), ('nvm', 0.5), ('downlinks', 0.5), ('cold', 1),
             ('no-gateway', 1.2), ('lockout', 0.3)]

FIRMWARE = ['LoRaWAN/App/app_lorawan.c', 'Core/Src/sys_sensors.c', 'Core/Src/runtime_health.c',
            'Core/Src/standby.c', 'Core/Src/power_policy.c', 'Core/Src/device_settings.c',
            'Core/Src/fault_report.c', 'Core/Src/link_check.c', 'Core/Src/solar.c', 'Core/Src/payload.c',
            'Core/Src/pulse_counter.c', 'Core/Src/board_temp.c', 'Core/Src/nvm_store.c', 'Core/Src/devnonce_guard.c',
            'Utilities/timer/stm32_timer.c']
SIMSRC = ['sim_main.c', 'sim_hw.c', 'sim_modem.c', 'fw_glue.c']


def build(out: Path) -> Path:
    # lora_app.c byte for byte in the build directory: its quoted includes then
    # resolve to the stand-ins, never to se-identity-local.h with real keys.
    (out / 'lora_app.c').write_bytes((ROOT / 'LoRaWAN/App/lora_app.c').read_bytes())
    inc = [out, SIM / 'include', SIM, ROOT / 'Core/Inc', ROOT / 'LoRaWAN/App', ROOT / 'Utilities/timer',
           LBM / 'smtc_modem_api']
    flags = ['cc', '-std=gnu11', '-O2', '-g', '-DENDNODE', '-DNUMBER_OF_STACKS=1', '-Wall', '-Wextra', '-Werror',
             # lora_app.c as shipped: unused callback parameters and an ST macro idiom
             '-Wno-unused-parameter', '-Wno-unused-function', '-Wno-unused-but-set-variable',
             '-Wno-missing-field-initializers', '-Wno-sign-compare']
    flags += [f'-I{p}' for p in inc]
    exe = out / 'station_sim'
    objs = []
    for src in [*(ROOT / f for f in FIRMWARE), *(SIM / f for f in SIMSRC)]:
        obj = out / (src.stem + '.o')
        subprocess.run(flags + ['-c', str(src), '-o', str(obj)], check=True)
        objs.append(str(obj))
    subprocess.run(['cc', *objs, '-lm', '-o', str(exe)], check=True)
    return exe


def run_one(exe: Path, name: str, years: float, seed: int):
    t0 = time.time()
    p = subprocess.run([str(exe), name, str(years), str(seed)], capture_output=True, text=True)
    return name, p.returncode, p.stdout + p.stderr, time.time() - t0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--scenario', action='append', help='only these scenarios (repeatable)')
    ap.add_argument('--years', type=float, help='virtual years for every selected scenario')
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--quick', action='store_true', help='60 virtual days each (smoke test)')
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    args = ap.parse_args()
    known = dict(SCENARIOS)
    chosen = args.scenario or [n for n, _ in SCENARIOS]
    for n in chosen:
        if n not in known:
            print(f'unknown scenario {n}; known: {", ".join(known)}')
            return 2
    with tempfile.TemporaryDirectory(prefix='hydronode-sim-') as tmp:
        t0 = time.time()
        exe = build(Path(tmp))
        print(f'built in {time.time() - t0:.1f} s')
        jobs = [(n, 60 / 365 if args.quick else (args.years or known[n])) for n in chosen]
        findings = 0
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
            futures = [pool.submit(run_one, exe, n, y, args.seed) for n, y in jobs]
            for f in futures:
                name, code, out, secs = f.result()
                print(out.rstrip())
                print()
                if code != 0 or f'RESULT {name} ok' not in out:
                    findings += 1
        print(f'total {time.time() - t0:.0f} s wall; {findings} of {len(jobs)} scenarios with findings')
    return 1 if findings else 0


if __name__ == '__main__':
    sys.exit(main())
