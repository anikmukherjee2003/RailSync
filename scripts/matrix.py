"""Isolate each data point and record server process resource usage on Linux."""
import csv
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import time

binary = Path(sys.argv[1]).resolve()
out = Path(sys.argv[2]).resolve()
base = json.loads(Path('config/server.json').read_text())
results = out / 'tcp.csv'
if results.exists():
    raise SystemExit("Choose a new results directory")
count = int(os.getenv('REQUESTS', '1000'))
levels = [int(x) for x in os.getenv('CLIENTS', '1 10 25 50 100 500').split()]
pools = [int(x) for x in os.getenv('WORKERS', '4 8 16 32').split()]
workloads = os.getenv('WORKLOADS', 'search booking mixed hot churn').split()


def usage(pid):
    fields = Path(f'/proc/{pid}/stat').read_text().split()
    return (int(fields[13]) + int(fields[14])) / os.sysconf('SC_CLK_TCK')


def measure(folder, workers, clients, workload):
    config = folder / 'config.json'
    database = folder / 'bench.db'
    config.write_text(json.dumps(dict(base, port=0, database=str(database), workers=workers,
                                      queue=1024, max_connections=1100, busy_ms=15000,
                                      log_level='ERROR')))
    proc = subprocess.Popen([binary / 'railsync_server', '--config', config, '--seed'],
                            stdout=subprocess.PIPE, text=True)
    try:
        ready = proc.stdout.readline().split()
        if not ready or ready[0] != 'READY':
            raise RuntimeError('Server startup failed')
        start = time.monotonic()
        cpu = usage(proc.pid)
        result = subprocess.run([binary / 'railsync_bench', '--port', ready[1],
                                 '--clients', str(clients), '--workers', str(workers),
                                 '--workload', workload, '--seed', '42', '--requests', str(count),
                                 '--csv', results])
        if result.returncode not in (0, 2):
            raise RuntimeError('Benchmark could not run')
        used = usage(proc.pid) - cpu
        wall = time.monotonic() - start
        high = next(line.split()[1] for line in Path(f'/proc/{proc.pid}/status')
                    .read_text().splitlines() if line.startswith('VmHWM:'))
    finally:
        proc.terminate()
        if proc.wait(timeout=30) != 0:
            raise RuntimeError('Server shutdown failed')
    with sqlite3.connect(database) as db:
        assert db.execute("pragma integrity_check").fetchone() == ('ok',)
        assert not db.execute("pragma foreign_key_check").fetchall()
        assert not db.execute("""select p.id from passengers p join bookings b on p.booking=b.id
            left join allocations a on a.passenger=p.id group by p.id
            having count(a.segment) != case when b.status='CONFIRMED' then b.last-b.first else 0 end
            or count(distinct a.seat)>1 or min(a.segment)<b.first or max(a.segment)>=b.last""").fetchall()
        if workload == 'hot':
            assert db.execute("select count(*) from bookings where status='CONFIRMED'").fetchone()[0] == 1
    return [workload, workers, clients, round(wall, 4), round(100*used/wall, 2), high]


with (out / 'server.csv').open('x', newline='') as file:
    writer = csv.writer(file, lineterminator='\n')
    writer.writerow(['workload', 'workers', 'clients', 'wall_s', 'server_cpu_pct', 'peak_kib'])
    for workload in workloads:
        for workers in pools:
            for clients in levels:
                with tempfile.TemporaryDirectory(prefix='railsync-bench-') as tmp:
                    writer.writerow(measure(Path(tmp), workers, clients, workload))
                    file.flush()
