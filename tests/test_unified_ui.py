"""Host checks for the shared C++ UI; no printer or native activation."""
from pathlib import Path
import json
import subprocess
import pytest
ROOT = Path(__file__).resolve().parents[1]
UI = ROOT/'client-preload/unified-ui'
VENDOR = ROOT/'client-preload/openace-compat/screen1113/source/vendor'


def compile_cpp(source, destination, includes=()):
    subprocess.run(['g++', '-std=c++11', '-Wall', '-Wextra', '-Werror', '-pthread', '-I'+str(UI), '-I'+str(VENDOR), *('-I'+str(path) for path in includes), str(source), '-o', str(destination)], check=True)


def test_helper_worker_runs_one_job_at_a_time(tmp_path):
    executable = tmp_path/'helper-worker'
    compile_cpp(ROOT/'tests/unified_ui/helper_worker.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_manual_command_worker_keeps_status_and_stop_available(tmp_path):
    executable = tmp_path/'manual-command-worker'
    compile_cpp(ROOT/'tests/unified_ui/manual_command_worker.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_unit_removal_review_preserves_unrelated_tools(tmp_path):
    executable = tmp_path/'unit-removal'
    compile_cpp(ROOT/'tests/unified_ui/unit_removal.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_unit_replacement_requires_bound_identity_and_persistence(tmp_path):
    executable = tmp_path/'unit-replacement'
    compile_cpp(ROOT/'tests/unified_ui/unit_replacement.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_unit_mapping_preserves_tools_and_aliases(tmp_path):
    executable = tmp_path/'tool-map-edit'
    compile_cpp(ROOT/'tests/unified_ui/tool_map_edit.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_setup_completion_durability(tmp_path):
    executable = tmp_path/'setup-completion'
    compile_cpp(ROOT/'tests/unified_ui/setup_completion.cpp', executable)
    subprocess.run([str(executable), str(tmp_path)], check=True, timeout=15)


def test_recovery_retirement_review_and_readback(tmp_path):
    executable = tmp_path/'recovery-retirement'
    compile_cpp(ROOT/'tests/unified_ui/recovery_retirement.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_legacy_overlay_sync_preserves_widgets_and_press_identity(tmp_path):
    executable = tmp_path/'legacy-sync'
    subprocess.run(['g++', '-std=c++11', '-Wall', '-Wextra', '-Werror',
                    '-I'+str(VENDOR),
                    '-I'+str(ROOT/'client-preload/openace-compat/screen1113/source/client'),
                    str(ROOT/'tests/unified_ui/legacy_sync.cpp'), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_controller_boundaries(tmp_path):
    executable=tmp_path/'controller'
    compile_cpp(ROOT/'tests/unified_ui/controller.cpp', executable)
    subprocess.run([str(executable), str(UI/'fixture.json')], check=True)


def test_usb_copy_reservation_and_result_binding(tmp_path):
    executable = tmp_path/'usb-import'
    compile_cpp(ROOT/'tests/unified_ui/usb_import.cpp', executable)
    subprocess.run([str(executable)], check=True)


def test_usb_copy_worker_does_not_block_ui_or_reuse_origin(tmp_path):
    executable = tmp_path/'usb-copy-worker'
    compile_cpp(ROOT/'tests/unified_ui/usb_copy_worker.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_openace_typed_adapter(tmp_path):
    executable=tmp_path/'backend'
    compile_cpp(ROOT/'tests/unified_ui/backend.cpp', executable)
    subprocess.run([str(executable), str(ROOT/'client-preload/openace-compat/screen1113/fixtures/management_structured1080.json')], check=True)


def test_native_runtime_compiles(tmp_path):
    source=tmp_path/'native.cpp'
    source.write_text('#include "native/runtime.hpp"\nint main(){return 0;}\n')
    compile_cpp(source,tmp_path/'native')


def test_profile_matches_stock_binary_when_available():
    import hashlib
    binary=ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'
    if not binary.exists(): pytest.skip('local firmware analysis file is not distributed')
    data=binary.read_bytes()
    profile=json.loads((UI/'native/profile1113.json').read_text())
    assert hashlib.sha256(data).hexdigest()==profile['client_sha256']
    for row in profile['functions']:
        offset=int(row['address'],16)-0x400000
        assert data[offset:offset+32].hex()==row['bytes']


def test_real_status_projection(tmp_path):
    executable=tmp_path/'projection'
    compile_cpp(ROOT/'tests/unified_ui/projection.cpp', executable)
    subprocess.run([str(executable), str(ROOT/'client-preload/openace-compat/screen1113/fixtures/management_structured1080.json'),
                    str(ROOT/'tests/fixtures/openace/openace_ui.slot_at_hub.json'),
                    str(ROOT/'tests/fixtures/openace/openace_ui.unload_stuck.json')], check=True)


@pytest.fixture(scope='module')
def native_lifecycle_binary(tmp_path_factory):
    executable=tmp_path_factory.mktemp('native-lifecycle')/'native-lifecycle'
    compile_cpp(ROOT/'tests/unified_ui/native_lifecycle.cpp', executable, includes=(VENDOR.parent/'client',))
    return executable


def test_native_lvgl_lifetimes_and_scroll(native_lifecycle_binary):
    subprocess.run([str(native_lifecycle_binary), str(UI/'fixture.json'), str(ROOT/'client-preload/openace-compat/screen1113/fixtures/management_structured1080.json')], check=True)


def test_standalone_heater_delivery_and_readback(tmp_path):
    executable=tmp_path/'standalone'
    compile_cpp(ROOT/'tests/unified_ui/standalone.cpp', executable)
    subprocess.run([str(executable)], check=True)


def test_native_file_metadata_preview(tmp_path):
    executable=tmp_path/'preview'
    compile_cpp(ROOT/'tests/unified_ui/preview.cpp', executable)
    subprocess.run([str(executable)], check=True)


def test_native_thumbnail_bounds_and_cache(tmp_path):
    import base64
    root=tmp_path/'gcodes'
    thumbs=root/'folder/.thumbs'
    thumbs.mkdir(parents=True)
    png=base64.b64decode('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+aKx8AAAAASUVORK5CYII=')
    (thumbs/'image.png').write_bytes(png)
    outside=tmp_path/'outside.png'
    outside.write_bytes(png)
    (thumbs/'escape.png').symlink_to(outside)
    huge=bytearray(png)
    huge[16:20]=(100000).to_bytes(4,'big')
    (thumbs/'oversized.png').write_bytes(huge)
    (thumbs/'bad.png').write_bytes(b'not an image'*10)
    executable=tmp_path/'thumbnail'
    compile_cpp(ROOT/'tests/unified_ui/thumbnail.cpp', executable)
    subprocess.run([str(executable), str(root)], check=True)


def test_running_now_registry_and_sources(tmp_path):
    executable = tmp_path / 'running-now'
    compile_cpp(ROOT / 'tests/unified_ui/running_now.cpp', executable)
    subprocess.run([str(executable)], check=True)


def test_native_filament_procedure_review(tmp_path):
    executable = tmp_path / 'filament-procedure-review'
    compile_cpp(ROOT / 'tests/unified_ui/filament_procedure_review.cpp', executable)
    subprocess.run([str(executable)], check=True)


def test_recovery_retained_without_legacy_setup(tmp_path):
    executable = tmp_path/'recovery-ownership'
    client = ROOT/'client-preload/openace-compat/screen1113/source/client'
    subprocess.run(['g++', '-std=c++11', '-Wall', '-Wextra', '-Werror', '-pthread',
                    '-I'+str(client), '-I'+str(VENDOR),
                    str(ROOT/'tests/unified_ui/recovery_ownership.cpp'),
                    '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)


def test_real_loopback_transport_allows_only_explicit_cancel_route(tmp_path):
    from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
    from threading import Thread
    import time
    executable = tmp_path/'loopback-cancel'
    compile_cpp(ROOT/'tests/unified_ui/loopback_cancel.cpp', executable)
    received = []
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args): pass
        def do_GET(self):
            if self.path == '/server/files/roots':
                self.send_response(503)
                self.send_header('Content-Length', '0')
                self.end_headers()
                return
            time.sleep(1.15 if self.path.startswith('/printer/objects/query?') else 2.1)
            payload = b'{"result":"ok"}'
            try:
                self.send_response(200)
                self.send_header('Content-Length', str(len(payload)))
                self.end_headers()
                self.wfile.write(payload)
            except (BrokenPipeError, ConnectionResetError):
                pass  # Expected when the bounded client has already timed out.
        def do_POST(self):
            data = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
            received.append((self.path, data))
            if self.path == '/server/jsonrpc':
                assert data['jsonrpc'] == '2.0'
                assert data['method'] == 'printer.gcode.script'
                script = data['params']['script']
                if script == 'DROP':
                    self.close_connection = True
                    return
                status, reply = 200, {'jsonrpc': '2.0', 'id': 1, 'result': 'ok'}
                if script == 'ERROR':
                    reply = {'jsonrpc': '2.0', 'id': 1, 'error': {'code': 400, 'message': 'Heat the selected nozzle\n'}}
                elif script == 'WRONG_ID':
                    reply['id'] = 2
                elif script == 'BOTH':
                    reply['error'] = {'code': 400, 'message': 'bad'}
                elif script == 'BAD_ERROR':
                    reply = {'jsonrpc': '2.0', 'id': 1, 'error': 'bad'}
            elif self.path == '/printer/wmp/bed_clearance/stop':
                status, reply = 200, {'result': {'state': 'stopping'}}
            elif data:
                status, reply = 200, {'result': {**data, 'state': 'requested'}}
            else:
                status, reply = 400, {'error': {'message': 'Filament operation changed'}}
            payload = json.dumps(reply).encode()
            self.send_response(status)
            self.send_header('Content-Length', str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)
    with ThreadingHTTPServer(('127.0.0.1', 0), Handler) as server:
        thread = Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            subprocess.run([str(executable), str(server.server_port)], check=True, timeout=20)
        finally:
            server.shutdown()
            thread.join()
    identity_call = ('/printer/wmp/identification/cancel', {'session': 'session-1', 'request': 'identity-1'})
    assert received.count(identity_call) == 1
    received.remove(identity_call)
    assert received == [
        (route, {'id': 'running-1', 'session': 'session-1', 'head': 'h2'})
        for route in ('/printer/wmp/extruder/refresh', '/printer/wmp/extruder/cancel', '/printer/wmp/toolhead/cancel', '/printer/wmp/dryer/start', '/printer/wmp/dryer/stop')
    ] + [
        ('/printer/wmp/filament_service/' + endpoint, {'id': 'running-1', 'session': 'session-1', 'head': 'h2'})
        for endpoint in ('review', 'submit', 'refresh', 'cancel', 'continue')
    ] + [
        ('/printer/wmp/recovery/review', {'id': 'running-1', 'session': 'session-1', 'head': 'h2'}),
        ('/printer/wmp/recovery/resolve_review', {'id': 'running-1', 'session': 'session-1', 'head': 'h2'}),
        ('/printer/wmp/recovery/retire_review', {'id': 'running-1', 'session': 'session-1', 'head': 'h2'}),
        ('/printer/wmp/recovery/retire_result', {'id': 'running-1', 'session': 'session-1', 'head': 'h2'}),
        ('/printer/wmp/recovery/stop', {'id': 'running-1', 'session': 'session-1', 'head': 'h2'}),
        ('/printer/wmp/print/cancel_review', {'id': 'running-1', 'session': 'session-1', 'head': 'h2'}),
        ('/printer/wmp/print/cancel', {'id': 'running-1', 'session': 'session-1', 'head': 'h2'}),
        ('/printer/wmp/print/cancel_resolve_review', {'id': 'running-1', 'session': 'session-1', 'head': 'h2'}),
        ('/printer/wmp/bed_clearance/stop', {}),
        ('/printer/wmp/filament/cancel', {'id': 'running-1', 'session': 'session-1', 'head': 'h2'}),
        ('/printer/wmp/toolhead/cancel', {'id': 'running-1', 'session': 'session-1', 'head': 'h2', 'action': 'take'}),
        ('/printer/wmp/filament/cancel', {}),
        ('/printer/wmp/probe_editor/stop', {'session': 'session-1', 'request': 'probe-1'}),
        ('/printer/wmp/probe_editor/stop', {}),
    ] + [('/server/jsonrpc', {'jsonrpc': '2.0', 'method': 'printer.gcode.script',
                            'params': {'script': script}, 'id': 1})
         for script in ['M105', 'ERROR', 'WMP_RECOVERY_CONTINUE REQUEST=' + 'a' * 2200,
                        'WMP_RETIRE_RECOVERY REQUEST=' + 'a' * 2200,
                        'WMP_START_PRINT REQUEST=' + 'a' * 8192,
                        'WMP_TOOL_MAP_APPLY SESSION=s ID=r REQUEST=' + 'a' * 65536,
                        'WRONG_ID', 'BOTH', 'BAD_ERROR', 'DROP']] + [
        ('/printer/openace/abort', {'id': 'select-42', 'reason': 'Stopped from the printer screen', 'intent': 'stop'}),
        ('/printer/openace/abort', {'id': 'select-42', 'reason': 'Stopped from the printer screen'}),
    ]


def test_recovery_request_retains_native_selection_and_execution_binding(tmp_path):
    executable = tmp_path / 'recovery-request'
    compile_cpp(ROOT/'tests/unified_ui/recovery_request.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_recovery_worker_keeps_status_and_stop_available_during_command_wait(tmp_path):
    executable = tmp_path / 'recovery-worker'
    compile_cpp(ROOT/'tests/unified_ui/recovery_worker.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_recovery_resolution_requires_separate_review_and_confirmation(tmp_path):
    executable = tmp_path/'recovery-resolution'
    compile_cpp(ROOT/'tests/unified_ui/recovery_resolution.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_print_cancel_worker_sends_cancel_print_from_live_state(tmp_path):
    executable = tmp_path/'print-cancel-worker'
    compile_cpp(ROOT/'tests/unified_ui/print_cancel_worker.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_print_cancel_resolution_requires_review_and_retains_bound_receipts(tmp_path):
    executable = tmp_path/'print-cancel-resolution'
    compile_cpp(ROOT/'tests/unified_ui/print_cancel_resolution.cpp', executable)
    subprocess.run([str(executable)], check=True)


def test_stock_remote_start_mapping_backup_boundary(tmp_path):
    import hashlib
    client = ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'
    if not client.exists():
        pytest.skip('local firmware analysis file is not distributed')
    binary = client.read_bytes()
    assert hashlib.sha256(binary).hexdigest() == 'b60c96c5caf980a127a3d284e5ac98e799dfd79691cb1a52aafd06fd818c4715'
    # The sole sender call in the reviewed remote-start loop, with return PC.
    address = 0x63dc1c
    word = int.from_bytes(binary[address-0x400000:address-0x400000+4], 'little')
    assert word >> 26 == 0b100101
    offset = word & 0x3ffffff
    if offset & 0x2000000:
        offset -= 0x4000000
    assert address + offset*4 == 0x614338
    executable = tmp_path/'mapping-backup'
    compile_cpp(ROOT/'tests/unified_ui/stock_mapping_backup.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_completed_display_dismissal_and_next_job(tmp_path):
    executable = tmp_path/'completed-display'
    compile_cpp(ROOT/'tests/unified_ui/completed_display.cpp', executable)
    subprocess.run([str(executable)], check=True)


def test_progress_panel_real_font_fit(native_lifecycle_binary):
    if not (ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client').is_file():
        pytest.skip('exact stock client required for font measurement')
    pytest.importorskip('unicorn')
    from native_font_measure import StockFontMeasure
    import select
    import os
    measure = StockFontMeasure(ROOT)
    process = subprocess.Popen([str(native_lifecycle_binary), '--progress-fit',
                                str(ROOT/'tests/fixtures/progress_panel_views.json')],
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    snapshots = []
    pending = b''
    try:
        while True:
            while b'\n' not in pending:
                assert select.select([process.stdout], [], [], 30)[0], 'Native fit harness stalled'
                chunk = os.read(process.stdout.fileno(), 65536)
                if not chunk:
                    break
                pending += chunk
            if b'\n' not in pending:
                break
            line, pending = pending.split(b'\n', 1)
            record = json.loads(line)
            if 'measure' in record:
                width, height = measure.measure(record['font'], record['measure'], record['width'])
                process.stdin.write((json.dumps({'width': width, 'height': height})+'\n').encode())
                process.stdin.flush()
                continue
            snapshots.append(record)
            if record['fits'] is not None:
                assert record['fits'] == record['expected_fit'], record['snapshot']
            for label in record['labels']:
                text_width, text_height = measure.measure(label['font'], label['text'], label['w'])
                if label['mode'] == 1:  # Explicit one-line name ellipsis.
                    text_height = measure.measure(label['font'], 'Ag', label['w'])[1]
                assert text_height <= label['h'], (record['snapshot'], label, text_height)
                if record['expected_fit'] or label['text'] == record['note']:
                    assert label['x'] >= 0 and label['y'] >= 0, (record['snapshot'], label)
                    assert label['x']+label['w'] <= record['width'], (record['snapshot'], label)
                    assert label['y']+label['h'] <= record['height'], (record['snapshot'], label)
                    parent = label['parent']
                    assert label['y'] >= parent['y'] and label['y']+label['h'] <= parent['y']+parent['h'], (record['snapshot'], label)
            if record['note']:
                assert any(label['text']==record['note'] for label in record['labels']), record
            if not record['expected_fit']:
                assert any(label['text']=='Scroll for more' for label in record['labels']), record
        assert process.wait(timeout=30) == 0
        assert len(snapshots) >= 12
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()


def test_runout_fallback_prologue_preserves_factory_execution(tmp_path):
    """Execute relocated ARM instructions, including their PC-relative ADRP."""
    unicorn = pytest.importorskip('unicorn')
    from unicorn import arm64_const as reg
    client = ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'
    if not client.exists():
        pytest.skip('exact stock client required')
    binary = client.read_bytes()
    prologue = binary[0x61ab5c-0x400000:0x61ab6c-0x400000]
    # A changed prologue must be reviewed before reusing this relocation.
    assert prologue.hex() == 'fd7ba5a9fd030091f30b00f9400107f0'
    source = tmp_path/'trampoline.cpp'
    source.write_text('''#include "native/stock_runout_gate.hpp"
#include <cstdio>
int main(){unsigned char source[16]={0},out[44];
 wmp_ui::native::stock_runout_trampoline(out,source);
 std::fwrite(out,1,sizeof(out),stdout);}
''')
    compile_cpp(source, tmp_path/'trampoline')
    relocated = bytearray(subprocess.check_output([str(tmp_path/'trampoline')]))
    relocated[:12] = prologue[:12]
    def execute(address, code):
        cpu = unicorn.Uc(unicorn.UC_ARCH_ARM64, unicorn.UC_MODE_ARM)
        for base in (0x610000, 0x2000000, 0x3000000):
            cpu.mem_map(base, 0x10000)
        cpu.mem_write(address, bytes(code))
        cpu.reg_write(reg.UC_ARM64_REG_SP, 0x300f000)
        cpu.reg_write(reg.UC_ARM64_REG_X19, 0x12345678)
        cpu.reg_write(reg.UC_ARM64_REG_X29, 0x76543210)
        cpu.reg_write(reg.UC_ARM64_REG_X30, 0xabcdef00)
        cpu.emu_start(address, 0x61ab6c, count=16)
        return ([cpu.reg_read(r) for r in (reg.UC_ARM64_REG_X0,
                 reg.UC_ARM64_REG_SP, reg.UC_ARM64_REG_X19,
                 reg.UC_ARM64_REG_X29, reg.UC_ARM64_REG_X30)],
                bytes(cpu.mem_read(0x300ee00, 0x200)))
    assert execute(0x61ab5c, prologue) == execute(0x2000000, relocated)


def test_screen_headers_with_factory_fonts(native_lifecycle_binary):
    if not (ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client').is_file():
        pytest.skip('exact stock client required for font measurement')
    pytest.importorskip('unicorn')
    from native_font_measure import StockFontMeasure
    measure = StockFontMeasure(ROOT)
    client = (ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client').read_bytes()
    # MOV W2/W1: root height425/width800, canvas height357/width696,
    # and canvas y34/x89. The keyboard keys remain factory-owned geometry.
    for address, word in [(0x52e44c, 0x52803522), (0x52e450, 0x52806401),
                          (0x52e508, 0x52802ca2), (0x52e50c, 0x52805701),
                          (0x52e518, 0x52800442), (0x52e51c, 0x52800b21)]:
        assert int.from_bytes(client[address-0x400000:address-0x400000+4], 'little') == word
    scenario_path = ROOT/'tests/fixtures/screen_header_scenarios.json'
    expected = json.loads(scenario_path.read_text())
    result = subprocess.run([str(native_lifecycle_binary), '--header-fit', str(UI/'fixture.json'), str(scenario_path)],
                            check=True, capture_output=True, text=True, timeout=20)
    scenes = [json.loads(line) for line in result.stdout.splitlines()]
    failures = []
    for scene in scenes:
        title = scene['title']
        assert scene['title_count'] == (1 if title else 0), scene
        for label in ([title] if title else []) + scene['actions']:
            width, height = measure.measure(label['font'], label['text'], label['w'])
            if label['mode'] == 1:
                height = measure.measure(label['font'], 'Ag', label['w'])[1]
            if height > label['h']:
                failures.append((scene['scene'], label['text'], 'wraps beyond header', height, label['h']))
            assert label['x'] >= 0 and label['x']+label['w'] <= scene['width'], scene
            assert label['y'] >= 0 and label['y']+label['h'] <= scene['height'], scene
        if title and scene['content_top'] >= 0:
            assert title['y']+title['h'] <= scene['content_top'], scene
        for action in scene['actions']:
            box = action['button']
            if not title:
                continue
            if scene['compact']:
                assert box['y'] > title['y']+title['h'], scene
            else:
                assert abs(box['y']-title['y']) <= 12, scene
                assert title['x']+title['w'] <= box['x'], scene
        ordered = sorted((a['button'] for a in scene['actions']), key=lambda b: b['x'])
        for left, right in zip(ordered, ordered[1:]):
            if left['y'] < right['y']+right['h'] and right['y'] < left['y']+left['h']:
                assert left['x']+left['w'] <= right['x'], scene
        for label in scene['body_labels']:
            for action in scene['actions']:
                box = action['button']
                if label['y'] < box['y']+box['h']:
                    failures.append((scene['scene'], label['text'], 'body starts inside header actions'))
        for previous, following in zip(scene['body_labels'], scene['body_labels'][1:]):
            assert previous['y']+previous['h'] <= following['y'], scene
    assert len(expected) == len(set(expected))
    assert sorted(s['scene'] for s in scenes) == sorted(expected)
    assert not failures, failures
def test_coordinated_filament_client_selects_reviews_and_runs(tmp_path):
    executable = tmp_path/'filament-service-client'
    compile_cpp(ROOT/'tests/unified_ui/filament_service_client.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_dryer_worker_keeps_stop_ordered_and_does_not_replay(tmp_path):
    executable = tmp_path/'dryer-worker'
    compile_cpp(ROOT/'tests/unified_ui/dryer_worker.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_material_poll_configuration_binding_and_live_evidence(tmp_path):
    executable = tmp_path/'material-poll'
    compile_cpp(ROOT/'tests/unified_ui/material_poll.cpp', executable)
    subprocess.run([str(executable)], check=True, timeout=15)


def test_openace_compact_screen_reader_public_fixtures(tmp_path):
    executable = tmp_path/'openace-screen-poll'
    compile_cpp(ROOT/'tests/unified_ui/wmp_openace_screen_poll.cpp', executable)
    subprocess.run([str(executable),
                    str(ROOT/'tests/fixtures/openace/material-screen-transition-draft.json'),
                    str(ROOT/'tests/fixtures/openace/live-screen-unit-current-draft.json'),
                    str(ROOT/'client-preload/openace-compat/screen1113/fixtures/management_structured1080.json'),
                    str(ROOT/'tests/fixtures/openace/live-screen-manual-current-draft.json')], check=True)


@pytest.mark.parametrize('mode',['standalone','preview','paired','producer','candidates','replacements','modern-adoption'])
def test_visible_runtime_subscription_request_counts(native_lifecycle_binary,mode):
    import time
    from test_native_status_socket import server, frame
    capture=ROOT/'tests/fixtures/openace/paired-producer-screen-replies.json'
    frames=json.loads(capture.read_text()) if mode=='producer' else []
    if mode in ('candidates','replacements'):
        capture=capture.with_name('paired-management-revision-replies.json')
        frames=json.loads(capture.read_text())[mode]
    # Klipper's reactor clock can differ from the screen's monotonic clock.
    def reactor_time():
        return time.monotonic() - 2.882
    def handler(connection,mask):
        now=reactor_time()
        wm=dict(protocol=1,session_id='a'*32,owner='standalone' if mode in ('standalone','preview') else 'openace',
                afc_metadata={'owner':'standalone' if mode in ('standalone','preview') else 'openace'},
                state_revision=1,healthy=True,observed_ms=int(now*1000),command_generation=0,
                metadata_revisions={'core':0,'filament':0})
        status={'wmp_screen':wm,'webhooks':{'state':'ready'},
                'extruder':{'temperature':30,'target':0,'can_extrude':False}}
        if mode=='paired':
            status['openace_live']=dict(session_id='ace',config_revision=0,tag_revision=0,management_revision=0,
                operation=None,fault_sequence=0,recovery_pending=False,material_change_prompt=None,
                connected={},slot_presence={})
            status['openace_material_state']=dict(session_id='ace',legacy_session_id=100,loaded={},
                blocked_tools={},active_tool_map={},filament_repair=[],manual_flow=None,job=None)
        if mode=='modern-adoption':
            ace0=dict(id='ace0',name='ACE 1',connected=True,slots=[
                dict(index=0,head='h0',present=True,material='PLA',color='#11aa55',temp=215)])
            ace1=dict(id='ace1',name='ACE 2',connected=True,slots=[
                dict(index=0,head='h0',present=True,material='PLA',color='#3388ff',temp=220)])
            status['openace_ui']=dict(schema=1,session='100',revision=1,config_revision=1,
                editor_revision=1,busy=None,features=['feed_unit'],job={'active':False},
                units=[ace0],heads=[],tools={},attention=None,unclaimed_candidates=0)
        if frames:status.update(frames[0]['status'])
        def send(**message):
            connection.sendall(frame(json.dumps(dict(jsonrpc='2.0',**message)).encode()))
        send(id=1,result=dict(status=status,eventtime=now))
        for temperature in range(31,41):
            time.sleep(.05)
            if mode=='preview' and temperature==38:
                send(method='notify_filelist_changed',params=[])
            actual=35.25 if mode=='preview' and temperature==36 else temperature
            delta={'extruder':{'temperature':actual}}
            if mode=='paired' and temperature in (34,38):delta['openace_live']={'management_revision':1 if temperature==34 else 2}
            if mode=='modern-adoption' and temperature==34:
                delta['openace_ui']=dict(revision=2,editor_revision=2,unclaimed_candidates=1)
            if mode=='modern-adoption' and temperature==38:
                delta['openace_ui']=dict(revision=3,editor_revision=3,config_revision=2,
                                         unclaimed_candidates=0,units=[ace0,ace1])
            changes=(33,36,39) if mode=='replacements' else (34,38)
            if frames and temperature in changes:delta.update(frames[1+changes.index(temperature)]['status'])
            send(method='notify_status_update',params=[delta,reactor_time()])
    with server(handler) as port:
        subprocess.run([str(native_lifecycle_binary),'--subscription',str(port),mode,*([str(capture)] if frames else [])],check=True,timeout=5)


def test_browser_preview_renders_production_pages(tmp_path):
    """The preview draws the widget trees the production views build."""
    import importlib.util
    spec = importlib.util.spec_from_file_location('unified_ui_preview', UI/'preview.py')
    preview = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(preview)
    data = preview.write(tmp_path, preview.build(tmp_path/'build'))
    pages = {page['id']: page for page in data['pages']}
    def shown(page_id):
        return [text for layer in pages[page_id]['layers'] for text in preview.visible_texts(layer)]
    def production(node, hidden=False):
        hidden = hidden or node['hidden']
        own = 0 if hidden or node.get('standin') else 1
        return own+sum(production(child, hidden) for child in node['children'])
    for scenario in ('fixture', 'openace1080'):
        for name in ('home', 'filament', 'tools', 'xyz'):
            page = pages[name+'-'+scenario]
            assert page['width'] == 800 and page['height'] == 480
            assert production(page['layers'][0]) > 0, page['id']
        assert 'Tools' in shown('xyz-'+scenario)               # StockNavigationTabs
        assert 'Video' not in shown('tools-'+scenario)
        for text in ('Head 1', 'Head 4', 'Distance (mm)', 'Nozzle temperature'):
            assert text in shown('tools-'+scenario), text         # StockToolheadView
    assert 'Generic PETG' in shown('filament-fixture') and 'ACE 1' in shown('filament-fixture')
    assert 'Connect an ACE unit to begin setup.' in shown('filament-openace1080')
    assert 'ACE 1 / Slot 1' in shown('tools-fixture') and 'Unload' in shown('tools-fixture')
    assert 'Raise bed\n25 mm' in shown('xyz-fixture-bed-raise')
    assert 'Raise bed\n25 mm' not in shown('xyz-fixture')       # bed_raise_available absent
    assert {'HOME Z', 'RAISE MORE'} <= set(shown('homing-fixture'))
    home = pages['home-fixture']['layers'][0]
    assert production(home) >= 4                                  # HomeMini indicators
    index = (tmp_path/'index.html').read_text()
    for page_id in pages:
        assert 'data-page="%s"' % page_id in index
    assert 'Generic PETG' in index and 'Distance (mm)' in index
