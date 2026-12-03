"""Actual module registration through the explicitly published offline factory.

Each order uses a fresh interpreter to isolate the producer's test package.
Native prerequisites are stand-ins; this is not stock-macro or hardware acceptance.
"""
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import pytest

ROOT = Path(__file__).resolve().parents[1]


def registration_case(factory_path, directory, order, configure_native=None, check=None):
    from types import SimpleNamespace
    sys.path.insert(0, str(ROOT / 'klipper_extras'))
    import wm_material
    spec = importlib.util.spec_from_file_location('public_registration', factory_path)
    factory = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(factory)
    source = os.environ.get('OPENACE_REGISTRATION_SOURCE')
    if source:
        # Explicitly published successor only; factory validates import origin.
        factory.SOURCE = Path(source).resolve()
    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    effects = []
    loaded = []

    def load_wm(printer):
        # Standard native prerequisites absent from this openACE-only harness.
        args = printer.get_start_args()
        config_path = directory / 'printer.cfg'
        config_path.write_text('[printer]\n')
        printer.get_start_args = lambda: dict(args, config_file=str(config_path))
        reactor = printer.get_reactor()
        if not hasattr(reactor, 'NOW'):
            reactor.NOW = 0.
        if not hasattr(reactor, 'register_callback'):
            def register_callback(callback, waketime=None):
                def once(now):
                    callback(now)
                    return reactor.NEVER
                return reactor.register_timer(once, reactor.monotonic() if waketime is None else waketime)
            reactor.register_callback = register_callback
        if printer.lookup_object('pause_resume', None) is None:
            printer.add_object('pause_resume', SimpleNamespace(
                get_status=lambda now: {'is_paused': False}))
        gcode = printer.lookup_object('gcode')
        # Native effect counters sit below the real ready-time wrappers.
        for name in ('SAVE_CONFIG', 'SAVE_CONFIG_NO_RESTART', 'CANCEL_PRINT'):
            gcode.register_command(name, None)
            gcode.register_command(name, lambda gcmd, name=name: effects.append(name))
        if configure_native is not None:
            configure_native(printer)
        config = factory.make_config(printer, 'wm_material', {
            'ini_path': str(directory / 'tmt1.ini'),
            'recovery_checkpoint_dir': str(directory / 'recovery'),
            'usb_profile_root': str(directory / 'usb'),
        })
        obj = wm_material.load_config(config)
        printer.add_object('wm_material', obj)
        loaded.append(obj)

    case = factory.boot(directory, load_wm=load_wm, order=order)
    try:
        wm = loaded[0]
        assert case.printer.lookup_object('wm_material') is wm
        assert case.printer.lookup_object('openace') is case.host
        commands = case.commands()
        # Both normal constructors survived; physical configuration remains WM's.
        for name, method in [('WM_MATERIAL_STATUS', wm.cmd_STATUS),
                             ('WMP_SET_NOZZLE', wm.cmd_SET_NOZZLE),
                             ('WMP_TOOLHEAD_ACTION', wm.cmd_TOOLHEAD_ACTION),
                             ('WMP_START_PRINT', wm.cmd_START_PRINT)]:
            assert case.command_handler(name) == method, (name, commands.get(name))
        assert commands['OPENACE_STATUS']['module'] != 'wm_material'
        expected_cancel = wm._command_routing().__class__.__module__ if order == 'after' else 'openace_lifecycle'
        assert commands['CANCEL_PRINT']['module'] == expected_cancel
        # Actual dispatch proves both outer-wrapper orders delegate exactly once.
        case.run('WM_MATERIAL_STATUS')
        case.run('OPENACE_STATUS')
        assert effects == []
        for name in ('SAVE_CONFIG_NO_RESTART', 'SAVE_CONFIG', 'CANCEL_PRINT'):
            before = list(effects)
            case.run(name)
            assert effects == before + [name], (name, effects)
        assert not wm._openace_print_cancellation.records
        report = {'order': order, 'commands': commands, 'native_effects': effects,
                  'scope': 'offline registration and idle delegation; native writers/cancel are stand-ins'}
        if check is not None:
            report['additional_check'] = check(case, wm)
        (directory / 'registration.json').write_text(json.dumps(report, indent=2))
    finally:
        case.close()


@pytest.mark.parametrize('order', ['before', 'after'])
def test_actual_module_registration_both_orders(tmp_path, order):
    factory = os.environ.get('OPENACE_REGISTRATION_FACTORY')
    if not factory:
        pytest.skip('Explicit public offline registration factory required')
    subprocess.run([sys.executable, str(Path(__file__).resolve()), factory,
                    str(tmp_path / order), order], check=True, timeout=60)


if __name__ == '__main__':
    registration_case(*sys.argv[1:])
