"""WM unload admission for a restored source through the public owner factory.

The factory models startup demotion, not a process reboot. Native head selection
is deliberately stopped before withdrawal; no successful physical unload claim.
"""
import os
from pathlib import Path
import subprocess
import sys
import pytest
from test_openace_registration_pairing import registration_case


def startup_case(factory, directory, order, change, source_mode):
    def configure_native(printer):
        webhooks = printer.lookup_object('webhooks')
        if not hasattr(webhooks, 'get_status'):
            webhooks.get_status = lambda now: dict(state='ready')

    def check(case, wm):
        now = case.printer.get_reactor().monotonic
        case.run('OPENACE_MAP_TOOL TOOL=2 HEAD=h1 UNIT=ace0 SLOT=0')
        case.run('OPENACE_SET_FILAMENT UNIT=ace0 SLOT=0 MATERIAL=PLA TEMP=220 COLOR=05D1F5')
        case.run('OPENACE_SOURCE_SET UNIT=ace0 SLOT=0 PATH_CLEAR_MM=900 UNLOAD_MODE=rollback_assist')
        case.set_inlet_presence('h1', True)
        # Seed the original verified source, then model its persisted startup state.
        case.run('OPENACE_RECOVER HEAD=h1 UNIT=ace0 SLOT=0 CONFIRM=1')
        case.restore_recorded_loads()
        loaded = case.host.get_status(now())['loaded']['h1']
        assert not loaded['verified'], loaded
        before = case.motion_calls()
        service = wm._filament_service
        request_id = 'wm-startup-' + change + '-' + source_mode
        source = 'ace0:0' if source_mode == 'explicit' else None
        review = service.review(wm.session_id, request_id, 'h1', 'unload', source)
        assert review['plan']['supported'] and review['plan']['allowed'], review
        assert case.motion_calls() == before
        assert case.host.get_status(now())['loaded']['h1'] == loaded
        # No recovery command after restoring the record: use the normal WM path.
        reason = 'Offline startup test: native head selection refused'
        case.fail_next_head_selection(reason)
        if change == 'clear':
            case.set_inlet_presence('h1', False)
        elif change == 'unreadable':
            case.set_inlet_unreadable('h1')
        elif change == 'identity':
            case.run('OPENACE_SET_FILAMENT UNIT=ace0 SLOT=0 MATERIAL=PLA TEMP=240')

        class Request:
            def __init__(self):
                self.params = dict(session=wm.session_id, id=request_id, head='h1',
                                   action='unload', token=review['token'])
                self.response = None
            def get_str(self, key, default=None): return self.params.get(key, default)
            def send(self, response): self.response = response
            def error(self, message): return ValueError(message)

        public_results = []
        port = case.host.filament_services
        execute = port.execute
        def capture_execute(*args, **kwargs):
            response = execute(*args, **kwargs)
            public_results.append(response)
            return response
        port.execute = capture_execute
        request = Request()
        service.handle_submit(request)
        assert request.response['state'] == 'running'
        expected = 'unknown' if change == 'none' else 'refused'
        case.wait(lambda: service.status().get('state') not in ('running', 'waiting', None))
        result = service.status()
        after = case.motion_calls()
        assert case.printer.lookup_object('extruder1').get_status(now())['target'] == 0
        if change != 'none':
            assert after == before, dict(before=before, after=after, result=result)
        assert result['state'] == expected, dict(wm=result, owner=case.host.filament_services.lookup(wm.session_id, request_id), returned=public_results, plan=review['plan'], before=before, after=after)
        if change == 'none':
            assert reason in result['reason'], result
            assert after['head_selection'] == before['head_selection'] + 1
            assert after['unload_preparation'] == before['unload_preparation']
            assert after['ace_move_commands'] == before['ace_move_commands']
        else:
            assert result['reason'] and reason not in result['reason'], result
            assert after == before
        assert case.printer.lookup_object('extruder1').get_status(now())['target'] == 0
        service.handle_submit(request)
        assert request.response['state'] == expected
        assert case.motion_calls() == after
        return dict(change=change, source_mode=source_mode, before=before, after=after, result=result,
                    scope='actual WM/public owner; startup-state model, injected native refusal')

    registration_case(factory, directory, order, configure_native, check)


@pytest.mark.parametrize('source_mode', ['implicit', 'explicit'])
@pytest.mark.parametrize('order', ['before', 'after'])
@pytest.mark.parametrize('change', ['none', 'clear', 'unreadable', 'identity'])
def test_wm_unload_after_startup_without_console_recovery(tmp_path, order, change, source_mode):
    factory = os.environ.get('OPENACE_REGISTRATION_FACTORY')
    if not factory:
        pytest.skip('Explicit public offline registration factory required')
    subprocess.run([sys.executable, str(Path(__file__).resolve()), factory,
                    str(tmp_path / order), order, change, source_mode], check=True, timeout=90)


if __name__ == '__main__':
    startup_case(*sys.argv[1:])
