"""Real loopback WebSocket framing and deadline tests; no printer endpoints."""
import base64
import hashlib
import json
import socket
import struct
import subprocess
import threading
import time
from contextlib import contextmanager
from pathlib import Path
import pytest

ROOT=Path(__file__).resolve().parents[1]


@pytest.fixture(scope='module')
def binary(tmp_path_factory):
    output=tmp_path_factory.mktemp('status-socket')/'client'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror',
        '-I'+str(ROOT/'client-preload/unified-ui'),
        '-I'+str(ROOT/'client-preload/openace-compat/screen1113/source/vendor'),
        str(ROOT/'tests/unified_ui/loopback_websocket.cpp'),'-o',str(output)],check=True)
    return output


def exact(connection, size):
    result=b''
    while len(result)<size:
        chunk=connection.recv(size-len(result))
        if not chunk:raise EOFError()
        result+=chunk
    return result


def client_frame(connection):
    a,b=exact(connection,2)
    assert b&128
    size=b&127
    if size==126:size=struct.unpack('!H',exact(connection,2))[0]
    mask=exact(connection,4)
    payload=exact(connection,size)
    return a&15,bytes(v^mask[i%4] for i,v in enumerate(payload)),mask


def frame(payload, opcode=1, fin=True):
    length=len(payload)
    encoded=bytes([length]) if length<126 else bytes([126])+struct.pack('!H',length)
    return bytes([(128 if fin else 0)|opcode])+encoded+payload


@contextmanager
def server(handler, bad_accept=False, drip=False, check_selection=None):
    failures=[]
    with socket.socket() as listener:
        listener.bind(('127.0.0.1',0));listener.listen();listener.settimeout(3)
        port=listener.getsockname()[1]
        def run():
            try:
                with listener.accept()[0] as connection:
                    connection.settimeout(3)
                    headers=b''
                    while b'\r\n\r\n' not in headers:headers+=connection.recv(1024)
                    lines=headers.decode().split('\r\n')
                    assert lines[0]=='GET /websocket HTTP/1.1'
                    values={k.lower():v.strip() for k,v in (line.split(':',1) for line in lines[1:] if ':' in line)}
                    key=values['sec-websocket-key']
                    assert len(base64.b64decode(key))==16
                    accept=base64.b64encode(hashlib.sha1((key+'258EAFA5-E914-47DA-95CA-C5AB0DC85B11').encode()).digest()).decode()
                    reply=('HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: keep-alive, Upgrade\r\nSec-WebSocket-Accept: '+('wrong' if bad_accept else accept)+'\r\n\r\n').encode()
                    if drip:
                        for byte in reply:
                            try:connection.sendall(bytes([byte]))
                            except (BrokenPipeError, ConnectionResetError):break
                            time.sleep(.01)
                        return
                    connection.sendall(reply)
                    if bad_accept:return
                    opcode,payload,mask=client_frame(connection)
                    request=json.loads(payload)
                    assert opcode==1 and request['method']=='printer.objects.subscribe'
                    assert request['params']['objects']['extruder']==['temperature','target','can_extrude']
                    if check_selection:
                        check_selection(request['params']['objects'])
                    handler(connection,mask)
                    try:connection.recv(1)
                    except ConnectionResetError:pass
            except BaseException as error:failures.append(error)
        thread=threading.Thread(target=run,daemon=True);thread.start()
        try:yield port
        finally:
            thread.join(4)
            assert not thread.is_alive()
            if failures:raise failures[0]


def test_fragmented_messages_with_interleaved_ping_and_fresh_client_masks(binary):
    def handler(connection,subscribe_mask):
        connection.sendall(frame(b'{"initial":',fin=False)+frame(b'check',opcode=9)+frame(b'1}',opcode=0))
        opcode,payload,pong_mask=client_frame(connection)
        assert opcode==10 and payload==b'check' and pong_mask!=subscribe_mask
        connection.sendall(frame(b'{"delta":2}'))
    with server(handler) as port:subprocess.run([str(binary),str(port),'messages','500'],check=True,timeout=4)


@pytest.mark.parametrize('payload',[
    b'\x81\xff'+struct.pack('!Q',300000),  # masked/oversized server frame
    b'\x81\x7f'+struct.pack('!Q',300000),  # oversized unmasked length
    b'\x80\x00',  # continuation with no preceding fragmented message
    b'\x09\x00',  # fragmented control frame
    b'\x88\x01x',  # invalid one-byte close body
    b'\xc1\x00',  # unnegotiated compression/RSV flag
])
def test_invalid_frame_disconnects_without_accepting_state(binary,payload):
    with server(lambda connection,mask:connection.sendall(payload)) as port:
        subprocess.run([str(binary),str(port),'error','500'],check=True,timeout=4)


def test_wrong_handshake_accept_is_rejected(binary):
    with server(lambda *args:None,bad_accept=True) as port:
        subprocess.run([str(binary),str(port),'error','500'],check=True,timeout=4)


def test_drip_fed_handshake_has_one_absolute_deadline(binary):
    start=time.monotonic()
    with server(lambda *args:None,drip=True) as port:
        subprocess.run([str(binary),str(port),'error','100'],check=True,timeout=2)
    assert time.monotonic()-start<1.


def test_status_retention_lifetimes_heartbeat_and_independent_heater_fields(tmp_path):
    binary=tmp_path/'subscription'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror',
        '-I'+str(ROOT/'client-preload/unified-ui'),
        '-I'+str(ROOT/'client-preload/openace-compat/screen1113/source/vendor'),
        str(ROOT/'tests/unified_ui/status_subscription.cpp'),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True,timeout=10)


@pytest.fixture(scope='module')
def feed_binary(tmp_path_factory):
    output=tmp_path_factory.mktemp('status-feed')/'client'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror',
        '-I'+str(ROOT/'client-preload/unified-ui'),
        '-I'+str(ROOT/'client-preload/openace-compat/screen1113/source/vendor'),
        str(ROOT/'tests/unified_ui/status_feed.cpp'),'-o',str(output)],check=True)
    return output


@pytest.mark.parametrize('scenario',['delta','paired','restarted_owner','missing_heater','missing_target','disconnect','silent','legacy_devices'])
def test_composed_moonraker_subscription(feed_binary,scenario):
    def handler(connection,mask):
        now=time.monotonic()
        status={'wmp_screen':dict(protocol=1,owner='standalone',session_id='wm',
                    state_revision=1,observed_ms=int(now*1000),healthy=True,metadata_revisions={'core':0}),
                'extruder':dict(temperature=185,target=190,can_extrude=False)}
        if scenario in ('paired','restarted_owner'):
            fixtures=ROOT/'tests/fixtures/openace'
            material=json.loads((fixtures/'material-screen-transition-draft.json').read_text())['printing']
            live=json.loads((fixtures/'live-screen-manual-current-draft.json').read_text())['manual_idle_in_job']
            # The two independently captured public examples form one simulated session here.
            live['session_id']=material['session_id']
            status['openace_live']=live
            status['openace_material_state']=dict(material,filament_repair=[{'reason':'prior repair'}])
            status['wmp_screen']['owner']='openace'
        if scenario=='legacy_devices':
            status['wmp_screen']['owner']='openace'
            status['openace']={'session_id':7,'devices':{'units':{'ace0':{'connected':True,'counter':1}}},
                               'inventory':{'ace0:0':{'material':'PLA','color':'#008060','transparent':True,'weight':900}}}
        if scenario=='missing_heater':del status['extruder']
        if scenario=='missing_target':del status['extruder']['target']
        replies=[dict(id=1,result=dict(status=status,eventtime=now))]
        if scenario=='restarted_owner':
            replies.append(dict(method='notify_status_update',params=[{'openace_live':{'session_id':'restarted'}},now+.001]))
        if scenario=='paired':
            replies.append(dict(method='notify_status_update',params=[{'openace_material_state':{'filament_repair':[]}},now]))
        if scenario in ('delta','paired'):
            replies.extend([dict(method='notify_status_update',params=[{'extruder':{'target':0}},now+.001]),
                            dict(method='notify_status_update',params=[{'extruder':{'can_extrude':True}},now+.002]),
                            dict(method='notify_filelist_changed',params=[])])
        if scenario=='disconnect':replies.append(dict(method='notify_klippy_disconnected'))
        if scenario=='legacy_devices':
            connection.sendall(frame(json.dumps(dict(jsonrpc='2.0',**replies[0])).encode()))
            time.sleep(.3)
            replies=[dict(method='notify_status_update',params=[
                {'openace':{'devices':{'units':{'ace0':{'connected':True,'counter':2}}},
                            'inventory':{'ace0:0':{'material':'PLA','color':'#008060','transparent':True,'weight':899}}}},now+.3]),
                dict(method='notify_filelist_changed',params=[])]
        connection.sendall(b''.join(frame(json.dumps(dict(jsonrpc='2.0',**reply)).encode()) for reply in replies))
    with server(handler) as port:
        subprocess.run([str(feed_binary),str(port),scenario],check=True,timeout=4)
