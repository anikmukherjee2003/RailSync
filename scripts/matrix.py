"""Run repeated TCP trials, each with a new server and seeded SQLite file."""
import csv
import json
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile

binary = Path(sys.argv[1]).resolve()
output = Path(sys.argv[2]).resolve() / 'tcp.csv'
base = json.loads(Path('config/server.json').read_text())
if output.exists():
    raise SystemExit('Choose a new output directory')


def trial(folder, workload, clients, requests):
    config = folder / 'server.json'
    db = folder / 'reservations.db'
    config.write_text(json.dumps(dict(base, database=str(db), port=0, queue=512,
                                      max_connections=520, busy_ms=15000)))
    with subprocess.Popen([binary / 'railsync_server', '--config', config, '--seed'],
                          stdout=subprocess.PIPE, text=True) as server:
        try:
            ready, port = server.stdout.readline().split()
            if ready != 'READY':
                raise RuntimeError('Server startup failed')
            subprocess.run([binary / 'railsync_bench', '--port', port, '--workload', workload,
                            '--clients', str(clients), '--requests', str(requests),
                            '--csv', output], check=True)
        finally:
            server.terminate()
            if server.wait(timeout=30) != 0:
                raise RuntimeError('Server shutdown failed')

    with sqlite3.connect(db) as sql:
        assert sql.execute('PRAGMA integrity_check').fetchone() == ('ok',)
        assert not sql.execute('PRAGMA foreign_key_check').fetchall()
        counts = dict(sql.execute('SELECT status,count(*) FROM bookings GROUP BY status'))
        expected = {'search': 0, 'booking': min((requests+1)//2, 144) + min(requests//2, 72), 'hot': 1}[workload]
        waiting = 0 if workload == 'search' else requests - expected
        assert counts.get('CONFIRMED', 0) == expected and counts.get('WAITLISTED', 0) == waiting
        assert not sql.execute("""SELECT p.id FROM passengers p JOIN bookings b ON p.booking=b.id
            LEFT JOIN allocations a ON a.passenger=p.id GROUP BY p.id
            HAVING count(a.segment) != CASE WHEN b.status='CONFIRMED' THEN b.last-b.first ELSE 0 END
            OR count(DISTINCT a.seat)>1 OR min(a.segment)<b.first OR max(a.segment)>=b.last""").fetchall()
    with output.open() as stream:
        row = list(csv.DictReader(stream))[-1]
        assert int(row['completed']) == requests and int(row['failed']) == 0
        assert int(row['confirmed']) == expected and int(row['waitlisted']) == waiting


for repeat in range(3):
    for clients in (1, 10, 50, 100, 500):
        for workload in ('search', 'booking', 'hot'):
            with tempfile.TemporaryDirectory(prefix='railsync-bench-') as tmp:
                trial(Path(tmp), workload, clients, 2000)
