"""Optional offline pairing of the WM consumer with a supplied public factory.

The producer owns the fixture and its emulated hardware. Only its documented
factory, public filament service and report are used here. No printer access.
Run with the producer's documented interpreter/cwd and this repo's
klipper_extras on PYTHONPATH; set OPENACE_FILAMENT_PAIRING_FACTORY to pairing.py.
"""
import importlib.util
import json
import os
from pathlib import Path
from types import SimpleNamespace

import pytest

def test_wm_consumer_load_swap_unload_against_public_factory(tmp_path):
    path = os.environ.get('OPENACE_FILAMENT_PAIRING_FACTORY')
    if not path:
        pytest.skip('Supply the ready producer public offline factory')
    from wmp_openace_filament_service import FilamentService, FilamentCommandContext
    from wmp_openace_adapter import OpenAceAdapter
    from wm_material import WMMaterial
    spec = importlib.util.spec_from_file_location('openace_public_pairing', path)
    factory = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(factory)
    case = factory.boot_ace(tmp_path)
    outcomes = []
    try:
        class Mutex:
            held = False

            def test(self): return self.held
            def __enter__(self):
                assert not self.held
                self.held = True
            def __exit__(self, *args): self.held = False

        class WebRequest:
            def __init__(self, **params): self.params, self.response = params, None
            def get_str(self, name): return self.params[name]
            def error(self, message): return ValueError(message)
            def send(self, response): self.response = response

        mutex, queue = Mutex(), []
        class ObservedPort:
            executes = 0

            def __getattr__(self, name):
                return getattr(case.host.filament_services, name)

            def execute(self, request, context):
                assert mutex.held  # Real WM submit handler acquired command ownership.
                saved = json.loads(Path(service.path).read_text())
                assert saved['records'][request.client_session + ':' + request.request_id]['state'] == 'running'
                self.executes += 1
                return case.host.filament_services.execute(request, context)

        port = ObservedPort()
        host = SimpleNamespace(filament_services=port)
        objects = {
            'openace': host,
            'print_stats': SimpleNamespace(get_status=lambda now: dict(state='standby')),
            'pause_resume': SimpleNamespace(get_status=lambda now: dict(is_paused=False)),
            'virtual_sdcard': SimpleNamespace(current_file=None, is_active=lambda: False, is_cmd_from_sd=lambda: False),
            'webhooks': SimpleNamespace(get_status=lambda now: dict(state='ready')),
            'gcode': SimpleNamespace(get_mutex=lambda: mutex),
        }
        printer = SimpleNamespace(lookup_object=lambda name, default=None: objects.get(name, default),
            is_shutdown=lambda: False,
            get_reactor=lambda: SimpleNamespace(monotonic=lambda: 1., register_callback=queue.append))
        adapter = OpenAceAdapter(printer, None)
        owner = WMMaterial.__new__(WMMaterial)
        owner.printer, owner.profile_path, owner.session_id = printer, str(tmp_path / 'filaments.json'), 'wm-paired'
        owner.filament_operation, owner.toolhead_operation = {}, {}
        owner._extruder_service = SimpleNamespace(result={}, journal_error='')
        service = FilamentService(owner, adapter,
            capture_context=lambda session, request_id: FilamentCommandContext(owner, session + ':' + request_id))
        owner._filament_service = service
        assert adapter.filament_services_available
        owner.filament_operation = dict(state='running')
        with pytest.raises(ValueError, match='manual operation'):
            service.review(owner.session_id, 'busy-review', 'h0', 'load')
        assert port.executes == 0
        owner.filament_operation = {}
        for index, (action, slot) in enumerate((('load', 0), ('load', 3), ('unload', None))):
            request_id = 'operation-%d' % index
            review = service.review(owner.session_id, request_id + '-choices', 'h0', action)
            if slot is not None:
                choices = [choice for choice in review['plan']['choices']
                           if choice['head'] == 'h0' and choice['kind'] == 'ace'
                           and choice['unit'] == 'ace0' and choice['slot'] == slot]
                assert len(choices) == 1, review
                source = choices[0]['id']
            else:
                source = review['plan']['selected_source']
            review = service.review(owner.session_id, request_id, 'h0', action, source)
            assert review['plan']['allowed'], review
            web_request = WebRequest(session=owner.session_id, id=request_id, head='h0',
                                     action=action, token=review['token'])
            service.handle_submit(web_request)
            queued = web_request.response
            assert queued['state'] == 'running' and len(queue) == 1
            assert port.executes == index and not mutex.held
            queue.pop()(1.)
            assert not mutex.held
            result = service.status()
            assert result['state'] == 'complete', result
            assert not service.unresolved()
            assert result['result']['facts']['loaded'] is (action == 'load')
            assert result['result']['facts']['empty'] is (action == 'unload')
            assert adapter.lookup_filament(owner.session_id, request_id, 'h0', action, source,
                                          result['review']['backend_session']) == result['result']
            assert adapter.status_filament(result['result']) == result['result']
            service.handle_submit(web_request)
            assert web_request.response == result and not queue
            assert port.executes == index + 1
            outcomes.append(result)
        restored = FilamentService(owner, adapter)
        assert restored.status()['state'] == 'complete' and not restored.unresolved()
        assert port.executes == 3
    finally:
        report = dict(printer_contact=False, wm_command_admission=True, wm_submit_handler=True,
                      simulated_printer_context=True, outcomes=outcomes, producer=case.report())
        (tmp_path / 'wm-pairing-report.json').write_text(json.dumps(report, indent=2) + '\n')
        case.close()
