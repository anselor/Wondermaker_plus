"""Real WM/public-owner failure handling; native docking is an injected fault.

No printer contact, physical docking reproduction, or successful unload claim.
"""
import os
from pathlib import Path
import subprocess
import sys
import pytest
from test_openace_registration_pairing import registration_case


def docking_failure_case(factory, directory, order):
    def configure_native(printer):
        # Native readiness surface omitted by the owner-only harness.
        webhooks = printer.lookup_object('webhooks')
        if not hasattr(webhooks, 'get_status'):
            webhooks.get_status = lambda now: dict(state='ready')
    def check(case, wm):
        now = case.printer.get_reactor().monotonic
        case.run('OPENACE_MAP_TOOL TOOL=0 HEAD=h1 UNIT=ace0 SLOT=0')
        case.run('OPENACE_SET_FILAMENT UNIT=ace0 SLOT=0 MATERIAL=PLA TEMP=220 COLOR=05D1F5')
        case.run('OPENACE_SOURCE_SET UNIT=ace0 SLOT=0 PATH_CLEAR_MM=900 UNLOAD_MODE=rollback_assist')
        # Simulated physical evidence for the offline public reconciliation only.
        case.set_inlet_presence('h1', True)
        case.run('OPENACE_RECOVER HEAD=h1 UNIT=ace0 SLOT=0 CONFIRM=1')
        assert case.host.get_status(now())['loaded']['h1']['verified']
        service = wm._filament_service
        request_id = 'wm-docking-failure'
        review = service.review(wm.session_id, request_id, 'h1', 'unload')
        assert review['plan']['supported'] and review['plan']['allowed'], review
        before = case.motion_calls()
        reason = 'Docking or unlock failed. Stop and inspect the head before recovery; automatic homing is blocked.'
        case.fail_next_head_selection(reason)
        class Request:
            def __init__(self):
                self.params = dict(session=wm.session_id, id=request_id, head='h1',
                                   action='unload', token=review['token'])
                self.response = None
            def get_str(self, key, default=None): return self.params.get(key, default)
            def send(self, response): self.response = response
            def error(self, message): return ValueError(message)
        request = Request()
        service.handle_submit(request)
        assert request.response['state'] == 'running'
        case.wait(lambda: service.status().get('state') == 'unknown')
        assert reason in service.status()['reason'], service.status()
        heater = case.printer.lookup_object('extruder1').get_status(now())
        assert heater['target'] == 0, heater
        after = case.motion_calls()
        assert after['head_selection'] == before['head_selection'] + 1
        assert after['unload_preparation'] == before['unload_preparation']
        assert after['ace_move_commands'] == before['ace_move_commands']
        refreshed = service.refresh(wm.session_id, request_id, 'h1')
        assert refreshed['state'] == 'unknown' and service.unresolved()
        assert reason in refreshed['reason']
        stopped = service.cancel(wm.session_id, request_id, 'h1')
        assert stopped['state'] == 'unknown' and stopped['cancel_requested']
        service.handle_submit(request)
        assert request.response['state'] == 'unknown'
        assert case.motion_calls() == after
        assert service.status()['result']['facts']['parser'] == 'unknown'
        assert service.status()['result']['facts']['assist_cleanup'] == 'unknown'
        return dict(before=before, after=after, result=service.status(),
                    scope='actual WM/openACE exception/receipt boundary; injected native failure, no hardware')
    registration_case(factory, directory, order, configure_native, check)


@pytest.mark.parametrize('order', ['before', 'after'])
def test_actual_wm_owner_preserve_docking_failure_without_replay(tmp_path, order):
    factory = os.environ.get('OPENACE_REGISTRATION_FACTORY')
    if not factory:
        pytest.skip('Explicit public offline registration factory required')
    subprocess.run([sys.executable, str(Path(__file__).resolve()), factory,
                    str(tmp_path / order), order], check=True, timeout=90)


if __name__ == '__main__':
    docking_failure_case(*sys.argv[1:])
