"""Bounded maintenance history without resurrecting retired commands."""
import pytest
from test_calibration_commands import AttemptCommand, setup, module
from test_calibration_save_result import machine


def ticket(runner, text='M400', number=None, sequence=0, request=None):
    number = 1 if number is None else number
    command = AttemptCommand(runner, text, request=request or ('%032x' % number), sequence=sequence)
    command.binding['TICKET'] = str(number)
    return command


def test_failed_save_stays_single_use_and_fresh_ticket_recovers(machine):
    p, runner, path, expected = machine
    runner.cmd_run(ticket(runner, number=1))
    p.on_run = lambda command: (_ for _ in ()).throw(RuntimeError('writer failed'))
    with pytest.raises(RuntimeError, match='writer failed'):
        runner.cmd_run(ticket(runner, 'SAVE_CONFIG', 1, 1))
    before = list(p.sent)
    with pytest.raises(RuntimeError): runner.cmd_run(ticket(runner, 'SAVE_CONFIG', 1, 2))
    assert p.sent == before
    p.on_run = lambda command: None
    runner.cmd_run(ticket(runner, number=2))
    assert not runner.failure

