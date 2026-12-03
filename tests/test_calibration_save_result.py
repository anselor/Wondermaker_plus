"""Maintenance save receipts confirm saved values, never whole-run completion."""
import configparser
import copy
import json
from pathlib import Path
from types import SimpleNamespace as NS
import pytest
from test_calibration_commands import Command, AttemptCommand, Printer, module, isolate_checkpoint_io


def parser(values):
    result = configparser.RawConfigParser()
    result.read_dict(values)
    return result


class SaveCommand(Command):
    def __init__(self, runner, request='b'*32, text='SAVE_CONFIG', session=None):
        super().__init__(text)
        self.session = runner.session if session is None else session
        self.request = request
    def get(self, key, default=''):
        return {'SESSION': self.session, 'REQUEST': self.request}.get(key, super().get(key, default))


@pytest.fixture
def machine(tmp_path):
    p = Printer()
    p.events = {}
    p.register_event_handler = lambda name, fn: p.events.setdefault(name, []).append(fn)
    path = tmp_path / 'printer.cfg'
    path.write_text(json.dumps({'extruder': {'pid_kp': '20'}}))
    expected = {'extruder': {'pid_kp': '30', 'pid_ki': '6', 'pid_kd': '34'},
                'input_shaper': {'shaper_type_x': 'mzv', 'shaper_freq_x': '40'}}
    config = NS(autosave=NS(fileconfig=parser(expected)), status_raw_config=copy.deepcopy(expected),
                status_save_pending={}, _read_config_file=lambda name: Path(name).read_text(),
                _find_autosave_data=lambda text: ('', text),
                _build_config_wrapper=lambda text, name: NS(fileconfig=parser(json.loads(text))))
    p.objects['configfile'] = config
    p.get_start_args = lambda: {'config_file': str(path)}
    p.restarts = []
    p.request_restart = lambda mode: p.restarts.append(mode)
    def save(command):
        if command == 'SAVE_CONFIG':
            path.write_text(json.dumps(expected))
            p.request_restart('firmware_restart')
    p.on_run = save
    runner = module.CalibrationCommands(p, p)
    isolate_checkpoint_io(runner)
    return p, runner, path, expected


def restore(p):
    runner = module.CalibrationCommands(p, p)
    isolate_checkpoint_io(runner)
    runner._restore_save_result()
    return runner


def test_interrupted_writer_with_matching_values_is_not_saved_evidence(machine):
    p, runner, path, expected = machine
    def interrupted(command):
        path.write_text(json.dumps(expected))
        p.request_restart('firmware_restart')
        raise KeyboardInterrupt('process loss before successful receipt')
    p.on_run = interrupted
    with pytest.raises(KeyboardInterrupt): runner.cmd_run(SaveCommand(runner))
    assert restore(p).save_result['state'] == 'unconfirmed'


def test_legacy_save_does_not_create_confirmed_receipt(machine):
    p, runner, path, expected = machine
    runner.cmd_run(Command('SAVE_CONFIG'))
    assert restore(p).save_result['state'] == 'unconfirmed'


@pytest.mark.parametrize('sync_number', [1, 2])
def test_intent_fsync_error_does_not_veto_save(machine, monkeypatch, sync_number):
    p, runner, path, expected = machine
    fsync = module.os.fsync
    calls = []
    def fail(fd):
        calls.append(fd)
        if len(calls) == sync_number: raise OSError('sync fault')
        fsync(fd)
    monkeypatch.setattr(module.os, 'fsync', fail)
    runner.cmd_run(SaveCommand(runner))
    assert p.sent == ['SAVE_CONFIG'] and restore(p).save_result['state'] == 'unconfirmed'
    assert not runner.failure and not p.off


def test_sequenced_stages_bind_final_save_to_same_attempt(machine):
    p, runner, path, config = machine
    runner.cmd_run(AttemptCommand(runner, 'G28'))
    runner.cmd_run(AttemptCommand(runner, 'M400', sequence=1))
    runner.cmd_run(AttemptCommand(runner, 'SAVE_CONFIG', sequence=2))
    assert runner.save_result['state'] == 'saved'
    assert runner.save_result['request'] == 'a' * 32
    assert runner.attempt_result['state'] == 'saved'
    with pytest.raises(RuntimeError, match='Calibration stopped'):
        runner.cmd_run(AttemptCommand(runner, 'SAVE_CONFIG', sequence=3))

