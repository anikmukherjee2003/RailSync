"""End-to-end checks using fresh files, real processes and ephemeral ports."""
import concurrent.futures
import contextlib
import json
import os
from pathlib import Path
import socket
import sqlite3
import struct
import subprocess
import sys
import tempfile
import threading
import time
import secrets

BIN = Path(sys.argv[1]).resolve()
ROOT = Path(__file__).resolve().parents[2]
SERVER = BIN / 'railsync_server'
CLIENT = BIN / 'railsync_client'
PASSWORD = secrets.token_hex(15)
CONFIG = json.loads((ROOT / 'config/server.json').read_text())


def frame(data):
    return struct.pack('!I', len(data)) + data


def read_exact(sock, count):
    data = bytearray()
    while len(data) < count:
        block = sock.recv(count - len(data))
        assert block, 'premature EOF'
        data.extend(block)
    return bytes(data)


def receive(sock):
    size, = struct.unpack('!I', read_exact(sock, 4))
    assert 0 < size <= 262144
    return json.loads(read_exact(sock, size))


def connect(port):
    return socket.create_connection(('127.0.0.1', port), 15)


def cli(port, op, payload=None, session='', error=None):
    proc = subprocess.run([CLIENT, '--port', str(port), op, '-'],
                          input=json.dumps(payload or {}), text=True,
                          env=dict(os.environ, RAILSYNC_SESSION=session),
                          stdout=subprocess.PIPE, timeout=20)
    assert proc.returncode == (2 if error else 0), (op, proc.returncode)
    reply = json.loads(proc.stdout)
    if error:
        assert reply['error']['code'] == error, op
        return
    assert reply['success'] and reply['request_id'] == 'cli', op
    return reply['data']


@contextlib.contextmanager
def running(config):
    with subprocess.Popen([SERVER, '--config', config], stdout=subprocess.PIPE,
                          text=True) as proc:
        line = proc.stdout.readline().split()
        assert line and line[0] == 'READY', line
        try:
            yield int(line[1])
        finally:
            proc.terminate()  # SIGTERM consumed by signalfd
            assert proc.wait(timeout=10) == 0


def protocol(port, token):
    request = dict(version=1, request_id='frag', operation='history', payload={}, session=token)
    wire = frame(json.dumps(request).encode())
    with connect(port) as sock:
        for part in (wire[:1], wire[1:3], wire[3:9], wire[9:]):
            sock.sendall(part)
            time.sleep(.01)
        assert receive(sock)['success']
        sock.sendall(frame(b'{') + wire + wire)
        assert receive(sock)['error']['code'] == 'INVALID'
        assert receive(sock)['success'] and receive(sock)['success']
        sock.sendall(struct.pack('!I', 262145))
        assert receive(sock)['error']['code'] == 'SIZE'
        assert not sock.recv(1)
    with connect(port) as sock:
        sock.sendall(wire[:12])
    with connect(port) as sock:
        sock.sendall(wire)
        assert receive(sock)['success']
    with connect(port) as idle:
        assert not idle.recv(1)


def last_seat(port, token):
    gate = threading.Barrier(100, timeout=15)

    def book(i):
        payload = dict(journey_id=1, source='HWH', destination='DHN',
                       passengers=[dict(name=f'Traveller {i}')], **{'class': 'CC'})
        data = dict(version=1, request_id=str(i), operation='book_ticket',
                    payload=payload, session=token)
        gate.wait()
        with connect(port) as sock:
            sock.sendall(frame(json.dumps(data).encode()))
            response = receive(sock)
            assert response['success'] and response['request_id'] == str(i)
            return response['data']['status']

    with concurrent.futures.ThreadPoolExecutor(100) as pool:
        results = list(pool.map(book, range(100)))
    assert results.count('CONFIRMED') == 1 and results.count('WAITLISTED') == 99


def exercise(folder):
    cfg, db = folder / 'server.json', folder / 'test.db'
    cfg.write_text(json.dumps(dict(CONFIG, port=0, database=str(db), workers=8,
                                   read_ms=1200, busy_ms=15000)))
    subprocess.run([SERVER, '--config', cfg, '--seed', '--admin', 'manager'],
                   input=PASSWORD + '\n', text=True, check=True)
    credentials = dict(username='traveller', password=PASSWORD)
    with running(cfg) as port:
        cli(port, 'register', dict(credentials, role='ADMIN'))
        menu = ['2', 'manager', PASSWORD, '11', '6', '3', '2030-01-15',
                'HWH', 'DHN', 'CC', '9', '0']
        terminal = subprocess.run([CLIENT, '--port', str(port)], input='\n'.join(menu) + '\n',
                                  text=True, stdout=subprocess.PIPE, check=True, timeout=20)
        assert 'Administration' in terminal.stdout and 'active_connections' in terminal.stdout
        assert 'Damodar Express' in terminal.stdout and 'Bengal Intercity' not in terminal.stdout
        assert PASSWORD not in terminal.stdout and '"session"' not in terminal.stdout
        cli(port, 'register', credentials, error='CONFLICT')
        cli(port, 'login', dict(credentials, password='wrong'), error='AUTH')
        token = cli(port, 'login', credentials)['session']
        cli(port, 'metrics', session=token, error='FORBIDDEN')
        cli(port, 'history', error='AUTH')
        admin = cli(port, 'login', dict(credentials, username='manager'))['session']
        cli(port, 'add_station', dict(station='PNBE', name='Patna'), admin)
        cli(port, 'add_train', dict(train='X', name='Special'), admin)
        cli(port, 'update_train', dict(train='X', name='Patna Special'), admin)
        stops = [dict(station=s, arrival=i*120, departure=i*120+5)
                 for i, s in enumerate(['GAYA', 'PNBE'])]
        cli(port, 'set_route', dict(train='X', stops=stops), admin)
        coaches = [{'coach': 'A1', 'capacity': 2, 'class': 'AC', 'fare_paise': 5600}]
        j = cli(port, 'create_journey', dict(train='X', date='2030-01-15', coaches=coaches), admin)
        assert len(cli(port, 'route', dict(train='X'), token)) == 2
        route = {'source': 'GAYA', 'destination': 'PNBE', 'class': 'AC'}
        result = cli(port, 'search', dict(route, date='2030-01-15'), token)
        assert result[0]['available'] == 2 and result[0]['name'] == 'Patna Special'
        party = dict(route, **j, passengers=[dict(name='Arun Kumar'), dict(name='Mira Roy')])
        a = cli(port, 'book_ticket', party, token)
        b = cli(port, 'book_ticket', party, token)
        assert a['status'] == 'CONFIRMED' and a['total_paise'] == 11200
        assert b['status'] == 'WAITLISTED' and b['position'] == 1
        assert cli(port, 'availability', dict(route, **j), token)['available'] == 0
        cli(port, 'cancel', dict(pnr=a['pnr']), admin, 'NOT_FOUND')
        cli(port, 'cancel', dict(pnr=a['pnr']), token)
        assert cli(port, 'pnr', dict(pnr=b['pnr']), token)['status'] == 'CONFIRMED'
        assert cli(port, 'pnr', dict(pnr=a['pnr']), token)['status'] == 'CANCELLED'
        protocol(port, token)
        last_seat(port, token)
        metrics = cli(port, 'metrics', session=admin)
        assert metrics['confirmed'] == 2 and metrics['waitlisted'] == 100
        assert metrics['cancellations'] == 1 and metrics['busy'] == 0
        cli(port, 'logout', session=admin)
        cli(port, 'metrics', session=admin, error='AUTH')
        idle = connect(port)
        # A successful connect can still be in the kernel backlog. Complete
        # a round trip so shutdown is testing an idle worker-owned socket.
        idle.sendall(frame(b'{}'))
        assert receive(idle)['error']['code'] == 'INVALID'
    assert not idle.recv(1)
    idle.close()
    with running(cfg) as port:
        assert cli(port, 'pnr', dict(pnr=b['pnr']), token)['status'] == 'CONFIRMED'
        first = cli(port, 'history', session=token)
        second = cli(port, 'history', dict(before=first[-1]['id']), token)
        last = cli(port, 'history', dict(before=second[-1]['id']), token)
        assert len(first) == len(second) == 50 and len(last) == 2
        assert len({ticket['pnr'] for ticket in first + second + last}) == 102
        assert cli(port, 'route', dict(train='X'), token)[1]['station'] == 'PNBE'
        cli(port, 'logout', session=token)
    with sqlite3.connect(db) as sql:
        assert sql.execute('pragma integrity_check').fetchone() == ('ok',)
        assert not sql.execute('pragma foreign_key_check').fetchall()
        assert sql.execute('select count(*) from allocations').fetchone() == (6,)
        assert not sql.execute('''select p.id from passengers p join bookings b on b.id=p.booking
           left join allocations a on a.passenger=p.id group by p.id
           having count(a.segment) != case when b.status='CONFIRMED' then b.last-b.first else 0 end
           or count(distinct a.seat)>1''').fetchall()
        assert not sql.execute('select 1 from users where password_hash=?', (PASSWORD,)).fetchall()
        assert sql.execute('select count(*) from sessions').fetchone() == (0,)
    cfg.write_text(json.dumps(dict(CONFIG, port=0, database=str(db), workers=1,
                                   max_connections=1, queue=2, read_ms=5000)))
    with running(cfg) as port:
        with connect(port) as idle, connect(port) as excess:
            assert receive(excess)['error']['code'] == 'OVERLOADED'
            idle.sendall(frame(b'{}'))
            assert receive(idle)['error']['code'] == 'INVALID'
    cfg.write_text(json.dumps(dict(CONFIG, port=0, database=str(db), log_level='ERROR')))
    with running(cfg) as port:
        csv_file = folder / 'timed.csv'
        subprocess.run([BIN / 'railsync_bench', '--port', str(port), '--csv', csv_file,
                        '--clients', '2', '--workload', 'mixed', '--seconds', '1',
                        '--search-pct', '100', '--contention', '10'], check=True, timeout=30)
        rows = csv_file.read_text().splitlines()
        assert len(rows) == 2
        sample = dict(zip(rows[0].split(','), rows[1].split(',')))
        assert float(sample['seconds']) >= 1 and int(sample['completed']) > 0
        assert sample['searches'] == sample['attempts']


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='railsync-tcp-') as temp:
        exercise(Path(temp))
    print('TCP, CLI, concurrency, SQL invariants, shutdown and restart passed')
