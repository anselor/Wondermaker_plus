"""Host checks for the shared C++ UI; no printer or native activation."""
from pathlib import Path
import os
import json
import re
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
                    str(ROOT/'tests/fixtures/openace/openace_ui.unload_stuck.json'),
                    str(ROOT/'tests/fixtures/openace/openace_ui.unit_identity.json'),
                    str(ROOT/'tests/fixtures/openace/openace_editor.unit_identity.json'),
                    str(ROOT/'tests/fixtures/openace/openace_ui.unit_identity_rows.json')], check=True)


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


def test_print_dialog_leveling_caption_fits_option_button():
    """The first print dialog option keeps the stock button; its caption must fit."""
    client_path = ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'
    if not client_path.is_file():
        pytest.skip('exact stock client required for font measurement')
    pytest.importorskip('unicorn')
    from native_font_measure import StockFontMeasure
    import struct
    client = client_path.read_bytes()
    # draw_preview options[0]: lv_obj_set_size(149, 30); icon lv_obj_align
    # LEFT_MID x 11; label lv_obj_align_to(icon, OUT_RIGHT_MID, 6, 0) with
    # MyriadPro_Regular_16 (ADRP/ADD 0x26297a0). btn_style: pad_all 0, border 1.
    for address, word in [(0x537ea4, 0x528003c2), (0x537ea8, 0x528012a1),
                          (0x537f3c, 0x52800162), (0x537f40, 0x528000e1),
                          (0x537f78, 0xd0010780), (0x537f7c, 0x911e8001),
                          (0x537fc0, 0x528000c3), (0x537fc4, 0x52800282),
                          (0x554034, 0x52800001), (0x55405c, 0x52800021)]:
        assert int.from_bytes(client[address-0x400000:address-0x400000+4], 'little') == word, hex(address)
    icon = ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/access/screen_maintenance_no_select.bin'
    icon_width = (struct.unpack('<I', icon.read_bytes()[:4])[0] >> 10) & 0x7ff
    assert icon_width == 20
    available = 149 - (1 + 11 + icon_width + 6)
    source = (UI/'native/stock_preview_page.hpp').read_text()
    caption = re.search(r'leveling_caption\(\)\{return "([^"]+)";\}', source).group(1)
    measure = StockFontMeasure(ROOT)
    font = 0x26297a0  # MyriadPro_Regular_16
    width, height = measure.measure(font, caption, 4000)
    assert width <= available, (caption, width, available)
    assert height == measure.measure(font, 'Ag', 4000)[1], (caption, height)


def test_bed_temperature_stepper_real_font_fit(native_lifecycle_binary):
    """Maintenance Bed Leveling stepper texts fit their labels in the stock fonts
    and start right of the stock row's second line."""
    if not (ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client').is_file():
        pytest.skip('exact stock client required for font measurement')
    pytest.importorskip('unicorn')
    from native_font_measure import StockFontMeasure
    measure = StockFontMeasure(ROOT)
    result = subprocess.run([str(native_lifecycle_binary), '--bed-temperature-fit'],
                            check=True, capture_output=True, text=True, timeout=20)
    labels = [json.loads(line) for line in result.stdout.splitlines()]
    assert [label['role'] for label in labels] == ['stock_detail', 'caption', 'value', 'value', 'button', 'button']
    detail = labels[0]
    # The stand-in second line is the stock text's measured width.
    assert measure.measure(0x26297a0, detail['text'], 4000)[0] <= detail['w']
    for label in labels[1:]:
        width, height = measure.measure(label['font'], label['text'], 4000)
        assert width <= label['w'] and height <= label['h'], (label, width, height)
    caption = labels[1]
    assert caption['x'] >= detail['x'] + detail['w'] + 8 or caption['y'] + caption['h'] <= detail['y']
    assert all(label['x'] + label['w'] <= label['row_w'] for label in labels[1:4])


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
        for text in ('Distance (mm)', 'Nozzle temperature'):
            assert text in shown('tools-'+scenario), text         # StockToolheadView
        assert not any(text.startswith('Head ') and len(text) == 6 for text in shown('tools-'+scenario))
    assert 'Generic PETG' in shown('filament-fixture') and 'ACE 1' in shown('filament-fixture')
    assert 'Connect an ACE unit to begin setup.' in shown('filament-openace1080')
    assert 'ACE 1 / Slot 1' in shown('tools-fixture') and 'Unload' in shown('tools-fixture')
    assert 'Raise bed\n25 mm' in shown('xyz-fixture-bed-raise')
    assert 'Raise bed\n25 mm' not in shown('xyz-fixture')       # bed_raise_available absent
    assert {'HOME Z', 'RAISE MORE'} <= set(shown('homing-fixture'))
    home = pages['home-fixture']['layers'][0]
    assert production(home) >= 4                                  # HomeMini indicators
    # Surface rule pages: each view drew its own nodes over the stock frame.
    surface = {'surface-tab-pane': 'Tab pane', 'surface-full-screen': 'Full screen'}
    surface_pages = [page for page in data['pages'] if page['scenario'] in surface]
    assert len(surface_pages) >= 16
    for page in surface_pages:
        assert page['note'].startswith(surface[page['scenario']]), page['id']
        assert sum(max(production(layer)-1, 0) for layer in page["layers"]) > 3, page["id"]
        assert 'Settings' in shown(page['id']), page['id']        # stock sidebar stand-in
    # Tools tab (screen_preview_tools.hpp): head chips and the filament tile use
    # the circled-number icons; four states.
    def tool_icons(page_id):
        def images(node, hidden=False):
            hidden = hidden or node['hidden']
            out = [node.get('image', '')] if not hidden and node.get('image') else []
            for child in node['children']:
                out += images(child, hidden)
            return out
        return [name.split('number_icon_')[1][0] for layer in pages[page_id]['layers'] for name in images(layer) if 'number_icon_' in name]
    tools = [page['id'] for page in data['pages'] if page['scenario'] == 'tools-tab']
    assert tools == ['tools-ace-fed', 'tools-hand-fed', 'tools-empty', 'tools-not-mounted']
    for page_id in tools:
        assert sum(production(layer) for layer in pages[page_id]['layers']) > 20, page_id
        assert sorted(set(tool_icons(page_id))) == ['1', '2', '3', '4'], page_id
        assert {'Distance (mm)', 'Nozzle temperature', 'Retract\n10 mm', 'Extrude\n10 mm'} <= set(shown(page_id)), page_id
    # Exactly one chip is orange: the head on the carriage.
    def orange_chips(page_id):
        def walk(node, hidden=False):
            hidden = hidden or node['hidden']
            out = 1 if not hidden and 'number_icon_' in node.get('image', '') and node.get('tint') == 0xffff6600 else 0
            return out + sum(walk(child, hidden) for child in node['children'])
        return sum(walk(layer) for layer in pages[page_id]['layers'])
    # Nozzle type: enabled where the nozzle dialog opens (save_nozzle).
    def nozzle_button(node):
        if any(c.get('text', '').startswith('0.4 mm / ') for c in node['children']):
            return node
        for child in node['children']:
            found = nozzle_button(child)
            if found:
                return found
        return None
    for page_id in tools:
        assert orange_chips(page_id) == 1, page_id
        assert not nozzle_button(pages[page_id]['layers'][0])['disabled'], page_id
    assert {'A1', 'Generic PLA', 'Unload', 'Dock'} <= set(shown('tools-ace-fed'))
    assert tool_icons('tools-ace-fed').count('1') == 2                 # chip and tile
    assert tool_icons('tools-hand-fed').count('4') == 2 and 'A1' not in shown('tools-hand-fed')
    assert {'Empty', 'Load'} <= set(shown('tools-empty')) and 'Mount' in shown('tools-not-mounted')
    # Mapping cards, source chooser and Filament trays (screen_preview_mapping.hpp).
    mapping = [page['id'] for page in data['pages'] if page['scenario'] in ('mapping-cards', 'filament-trays')]
    assert mapping == ['mapping-cards-1', 'mapping-cards-2', 'mapping-cards-4', 'mapping-cards-10', 'mapping-cards-10-scrolled',
                       'chooser', 'chooser-reason', 'chooser-4-units', 'filament-trays-1-unit', 'filament-trays-slot-menu',
                       'filament-trays-2-units', 'filament-trays-2-units-scrolled', 'filament-trays-hub-empty',
                       'filament-trays-icons', 'filament-trays-drying', 'filament-trays-unidentified']
    for page_id in mapping:
        assert sum(production(layer) for layer in pages[page_id]['layers']) > 10, page_id
    assert {'PLA', '>', '49 g', 'A1'} <= set(shown('mapping-cards-1'))
    # Heads are the stock circled-number icons; no visible "Head N" or "Detached".
    def images(node, hidden=False):
        hidden = hidden or node['hidden']
        out = [node.get('image', '')] if not hidden and node.get('image') else []
        for child in node['children']:
            out += images(child, hidden)
        return out
    def icons(page_id):
        return {name.split('number_icon_')[1][0] for layer in pages[page_id]['layers'] for name in images(layer) if 'number_icon_' in name}
    for page_id in mapping:
        assert not any(text in ('Head 1', 'Head 2', 'Head 3', 'Head 4', 'Detached') for text in shown(page_id)), page_id
    assert icons('mapping-cards-1') == {'1'} and icons('chooser') == {'1', '2', '3', '4'}
    assert {'1', '2', '4'} <= icons('filament-trays-hub-empty')
    assert 'Choose' in shown('mapping-cards-4') and 'Choose' in shown('print-dialog')
    assert {'Choose filament', 'CANCEL', 'ACE A', 'ACE B', 'External', '/', 'A1'} <= set(shown('chooser'))
    assert not any('at hub' in text for page_id in mapping for text in shown(page_id))
    assert 'B3 is not available for this filament.' in shown('chooser-reason')
    assert {'A3', 'Empty'} <= set(shown('filament-trays-hub-empty'))
    assert {'45%  1:20', 'Edit unit', 'Load'} <= set(shown('filament-trays-drying'))
    assert {'Edit', 'Load', 'Cancel'} <= set(shown('filament-trays-slot-menu'))
    assert 'Remove' in shown('filament-trays-unidentified')
    # Filament editor scrolled to the bottom (screen_preview_editor.hpp).
    for page_id in ('editor-scrolled-single', 'editor-scrolled-gradient', 'editor-scrolled-coextrusion'):
        assert 'Unsaved changes\nBack discards unsaved changes.' in shown(page_id), page_id
    assert 'Remove' in shown('editor-scrolled-gradient') and 'Remove' in shown('editor-scrolled-coextrusion')
    assert any('Gap above contact' in text for text in shown('probe-surface-tab-pane'))
    assert 'RE-PROBE' in shown('probe-surface-tab-pane') and 'REHOME X/Y' in shown('dock-rehome')
    assert {'Bed temperature', '55 \u00b0C', '-', '+'} <= set(shown('maintenance-bed-temperature'))
    # openACE: running step sentence (tab pane), config notice on About
    # WonderMaker+ (tab pane), start-up hold released by RESUME (alert).
    assert pages['openace-step-message']['scenario'] == 'surface-tab-pane'
    assert 'Feeding A2 to Head 2' in shown('openace-step-message')
    assert not any('attempt 2 of 5' in text.lower() for text in shown('openace-step-message'))
    assert pages['openace-config-notice']['scenario'] == 'surface-tab-pane'
    assert {'About WonderMaker+', 'CLOSE'} <= set(shown('openace-config-notice'))
    assert any('openACE settings: openACE ignored 1 setting; see the list.\nfeed_retries is not used by this version.' in text
               for text in shown('openace-config-notice'))
    assert pages['openace-hold']['scenario'] == 'surface-full-screen'
    assert {'Print paused - Head 2', 'RESUME', 'CLOSE'} <= set(shown('openace-hold'))
    assert 'Feed failed. Check the filament path from A2, then use Resume.' in shown('openace-hold')
    assert '_WMP_OPENACE_HOLD_RESUME' in pages['openace-hold']['note']
    assert 'openACE reports start_hold, openace_hold projected' in pages['openace-hold']['note']
    # An openACE without the step_message / start_hold features: the message
    # is the instruction, not the step line; the hold is not a hold and RESUME
    # is the ordinary saved-tool retry.
    def fonts(page_id, text):
        found = []
        def walk(node, hidden=False):
            hidden = hidden or node['hidden']
            if node.get('text') == text and not hidden and not node.get('standin'):
                found.append(node.get('font'))
            for child in node['children']:
                walk(child, hidden)
        for layer in pages[page_id]['layers']:
            walk(layer)
        return found
    assert fonts('openace-step-message', 'Feeding A2 to Head 2') == ['MyriadPro_Bold_24']
    assert fonts('openace-step-message-older', 'Feeding A2 to Head 2') == ['MyriadPro_Regular_22']
    assert 'openace_step_message=false' in pages['openace-step-message-older']['note']
    older = pages['openace-hold-older']
    assert older['scenario'] == 'surface-full-screen'
    assert 'no openace_hold' in older['note'] and 'RESUME sends WMP_RECOVERY_RETRY_TOOL' in older['note']
    assert '_WMP_OPENACE_HOLD_RESUME' not in older['note']
    assert {'Print paused - Head 2', 'RESUME', 'CLOSE'} <= set(shown('openace-hold-older'))
    for page_id in ('pause-prompt', 'm600-prompt', 'colour-picker-neutral', 'openace-activity'):
        assert page_id in pages, page_id
    # Nozzle scrub: tab pane (Settings sidebar stand-in), header actions only;
    # the RunningNow list leads back to it from another tab.
    scrub = ('nozzle-scrub', 'nozzle-scrub-scrub')
    for page_id in scrub:
        assert pages[page_id]['scenario'] == 'surface-tab-pane', page_id
        assert pages[page_id]['note'].startswith('Tab pane'), page_id
    assert {'CLEAN AGAIN', 'SAVE ANYWAY', 'CANCEL', 'Offset calibration'} <= set(shown('nozzle-scrub'))
    assert {'CONFIRM', 'Nozzle offset calibration'} <= set(shown('nozzle-scrub-scrub'))
    assert pages['running-now-scrub']['scenario'] == 'surface-tab-pane'
    assert 'Nozzle scrub' in shown('running-now-scrub')
    # Waiting on the person: the yellow badge on the status-bar icon and on
    # the list entry, over another tab (no popup).
    attention = pages['running-now-scrub-attention']
    assert attention['scenario'] == 'surface-tab-pane' and 'Nozzle scrub' in shown('running-now-scrub-attention')
    def colours(node, hidden=False):
        hidden = hidden or node['hidden']
        own = [] if hidden or node.get('standin') else [node.get('bg')]
        return own+[c for child in node['children'] for c in colours(child, hidden)]
    yellow = [c for layer in attention['layers'] for c in colours(layer) if c == 0xffffd600]
    assert len(yellow) == 2, yellow
    assert not any(c == 0xffffd600 for layer in pages['running-now-scrub']['layers'] for c in colours(layer))
    assert all(page['note'].startswith('Full screen (alert)') for page in surface_pages
               if page['scenario'] == 'surface-full-screen')
    # The hint appears only when content overflows.
    for page_id in ('homing-fixture', 'openace-activity', 'openace-step-message', 'openace-step-message-older', 'openace-hold', 'openace-hold-older', 'stop-result', 'calibration-result') + scrub:
        assert 'Scroll for more' not in shown(page_id), page_id
    index = (tmp_path/'index.html').read_text()
    for page_id in pages:
        assert 'data-page="%s"' % page_id in index
    assert 'Generic PETG' in index and 'Distance (mm)' in index


def test_every_button_caption_fits_one_line(native_lifecycle_binary, tmp_path):
    """Sweep: every caption of a button-sized clickable widget that the native
    lifecycle and header scenes render fits its caption box on the lines it
    has, in its factory font. The fake LVGL records captions when a button is
    tapped, deleted, or still live at exit (WMP_CAPTION_SWEEP)."""
    client = ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'
    if not client.is_file():
        pytest.skip('exact stock client required for font measurement')
    pytest.importorskip('unicorn')
    from native_font_measure import StockFontMeasure
    runs = {'lifecycle': [str(UI/'fixture.json'),
                          str(ROOT/'client-preload/openace-compat/screen1113/fixtures/management_structured1080.json')],
            'headers': ['--header-fit', str(UI/'fixture.json'), str(ROOT/'tests/fixtures/screen_header_scenarios.json')]}
    captions = {}
    for name, args in runs.items():
        output = tmp_path/(name+'.jsonl')
        subprocess.run([str(native_lifecycle_binary), *args], check=True, stdout=subprocess.DEVNULL,
                       env={**os.environ, 'WMP_CAPTION_SWEEP': str(output)}, timeout=600)
        for line in output.read_text().splitlines():
            row = json.loads(line)
            captions[(row['text'], row['font'], row['w'], row['h'])] = row
    texts = {row['text'] for row in captions.values()}
    # The sweep reaches the header, procedure, guide, jog and dialog buttons.
    for expected in ('VIEW PROGRESS', 'PAPER GUIDE', 'HIDE GUIDE', 'RE-PROBE', 'STOPPING', 'CLEAN AGAIN',
                     'SAVE ANYWAY', '+0.005', 'Cancel', 'Confirm', 'PRINT', 'TRY AGAIN',
                     'Flash the case light to get attention', 'Shake the head to get attention'):
        assert expected in texts, expected
    measure = StockFontMeasure(ROOT)
    failures = []
    for row in captions.values():
        if row['font'] not in measure.fonts:
            failures.append(('unmeasured font', row))
            continue
        line = measure.measure(row['font'], 'Ag', 4000)[1]
        width, height = measure.measure(row['font'], row['text'], max(1, row['w']))
        if width > row['w'] or height != line*(1+row['text'].count('\n')) or height > row['h']:
            failures.append((width, height, row))
    assert not failures, failures
