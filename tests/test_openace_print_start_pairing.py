"""Actual WM print submission and openACE admission, with native SD stand-ins."""
import json
import os
from pathlib import Path
import subprocess
import sys
import pytest
from test_openace_registration_pairing import registration_case


def print_case(factory, directory, order, scenario):
    native_starts, preparations = [], []
    context = {}

    def configure_native(printer):
        sd = printer.lookup_object('virtual_sdcard')
        root = Path(directory) / 'gcodes'
        root.mkdir(exist_ok=True)
        path = root / 'wm-start.gcode'
        path.write_text('; offline submission boundary\nG4 P1\n')
        sd.sdcard_dirname = str(root)
        sd.get_file_list = lambda recursive: [(path.name, path.stat().st_size)]
        context['path'] = path
        gcode = printer.lookup_object('gcode')
        gcode.register_command('SDCARD_PRINT_FILE',
                               lambda gcmd: native_starts.append(gcmd.get('FILENAME')))

        def prepare(gcmd):
            preparations.append('G31')
            if scenario == 'changed_file':
                path.write_text(path.read_text() + '; changed after review\n')
            elif scenario == 'changed_route':
                gcode.run_script_from_command('OPENACE_MAP_TOOL TOOL=7 HEAD=h0')
        gcode.register_command('G31', prepare)

    def check(case, wm):
        now = case.printer.get_reactor().monotonic
        case.run('OPENACE_MAP_TOOL TOOL=7 HEAD=h1')
        case.run('OPENACE_SET_FILAMENT HEAD=h1 MATERIAL=PLA TEMP=220 COLOR=FFFFFF')
        status = case.host.get_status(now())
        head = next(h for h in status['heads'] if h['id'] == 'h1')
        # Simulate the native inlet input, not any producer-private state.
        sensor = case.printer.lookup_object(head['toolhead_sensor'])
        sensor.runout_helper.filament_present = scenario != 'missing_filament'
        path = context['path']
        request = dict(id='wm-print-1', session=wm.session_id, owner='openace',
                       ace_session=status['session_id'], config_revision=status['config_revision'],
                       pairs=[[0, 7]], file=dict(path=path.name, size=path.stat().st_size,
                       modified=path.stat().st_mtime), leveling=False)
        command = 'WMP_START_PRINT REQUEST=' + json.dumps(request).encode().hex()
        error = ''
        if scenario == 'accepted':
            case.run(command)
            assert native_starts == [path.name]
            assert wm.print_submission['state'] == 'submitted'
            job = case.host.get_status(now())['job']
            assert job['active'] and job['file'] == path.name and job['pairs'] == [[0, 7]]
        else:
            expected = {'missing_filament': 'load filament before printing',
                        'changed_route': 'configuration or session changed',
                        'changed_file': 'Print file changed'}[scenario]
            with pytest.raises(Exception, match=expected) as caught:
                case.run(command)
            error = str(caught.value)
            assert native_starts == []
            # Missing-filament refusal originates inside the SD command wrapper.
            assert wm.print_submission['state'] == ('unknown' if scenario == 'missing_filament' else 'not_started')
            assert not case.host.get_status(now())['job']['active']
        assert preparations == ['G31']
        receipt = dict(wm.print_submission)
        # Repeated UI delivery cannot repeat preparation or the native start.
        with pytest.raises(Exception):
            case.run(command)
        assert wm.print_submission == receipt and preparations == ['G31']
        assert len(native_starts) == (1 if scenario == 'accepted' else 0)
        return dict(scenario=scenario, submission=receipt, preparations=preparations,
                    native_starts=native_starts, error=error,
                    job=case.host.get_status(now())['job'],
                    scope='direct-head submission/preflight only; native SD and preparation are stand-ins')

    registration_case(factory, directory, order, configure_native, check)


@pytest.mark.parametrize('order', ['before', 'after'])
@pytest.mark.parametrize('scenario', ['accepted', 'missing_filament', 'changed_route', 'changed_file'])
def test_actual_wm_and_openace_print_submission(tmp_path, order, scenario):
    factory = os.environ.get('OPENACE_REGISTRATION_FACTORY')
    if not factory:
        pytest.skip('Explicit public offline registration factory required')
    subprocess.run([sys.executable, str(Path(__file__).resolve()), factory,
                    str(tmp_path / order), order, scenario], check=True, timeout=60)


if __name__ == '__main__':
    print_case(*sys.argv[1:])
