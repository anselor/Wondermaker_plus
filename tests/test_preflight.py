"""Preflight validates prerequisites without touching installed components."""
import json
import io
from pathlib import Path, PureWindowsPath
import shutil
import subprocess
import sys
from types import SimpleNamespace as NS

import pytest
from test_deploy import deploy
import preflight

ROOT = Path(__file__).resolve().parents[1]


@pytest.mark.parametrize('interpreter', [sys.executable, shutil.which('python3.9')])
@pytest.mark.parametrize('sudo', [False, True])
def test_remote_transports_long_utf8_source_without_stdin_tokenizer_failure(interpreter, sudo):
    if interpreter is None:
        pytest.skip('Python 3.9 is not installed')
    source = 'value = ' + repr('文件' * 60000) + '\nprint(len(value))\n'
    stdin, stdout, stderr = io.StringIO(), io.BytesIO(), io.BytesIO()
    result = {}
    password = 'pássword'

    def finish():
        sent = stdin.getvalue()
        if sudo:
            assert sent.startswith(password + '\n')
            sent = sent[len(password) + 1:]
        assert sent.isascii()
        assert max(map(len, sent.splitlines())) <= 80
        completed = subprocess.run([interpreter, '-'], input=sent.encode('ascii'),
                                   capture_output=True)
        result['rc'] = completed.returncode
        stdout.write(completed.stdout)
        stderr.write(completed.stderr)
        stdout.seek(0)
        stderr.seek(0)

    stdin.channel = NS(shutdown_write=finish)
    stdout.channel = NS(recv_exit_status=lambda: result['rc'])

    def execute(command, timeout):
        assert command.endswith(' -')
        assert command.startswith('sudo -S -p "" -- ') == sudo
        assert timeout == 120
        return stdin, stdout, stderr

    ctx = NS(ssh=lambda: NS(exec_command=execute), password=password,
             DeployError=deploy.DeployError)
    assert preflight.remote(ctx, source, sudo=sudo, quiet=True) == '120000\n'


def historical_package(monkeypatch):
    """Exercise the installer path used when no current screen package exists."""
    import preload_bundle
    monkeypatch.setattr(preload_bundle, 'bundle_relative', lambda root: preload_bundle.BUNDLE)


def test_light_preflight_checks_gpio_access_without_changing_it(monkeypatch):
    paths, scripts = [], []
    monkeypatch.setattr(preflight, 'config_plan', lambda ctx: (
        {'printer.cfg': '[wmp_case_light]\n'}, '[wmp_case_light]\n'))
    monkeypatch.setattr(preflight, 'require_paths', lambda ctx, **kw: paths.append(kw))
    monkeypatch.setattr(preflight, 'remote', lambda ctx, code, **kw: scripts.append(code))
    ctx = NS(config_only=False, user='test', ssh=lambda: None, sftp=lambda: None)
    preflight.config(ctx)
    assert paths[0]['writable_files'] == ['/sys/class/gpio/gpio76/value']
    assert 'CaseLight' in scripts[0]  # remote syntax-check covers the helper too


def test_every_generated_remote_script_has_valid_python_syntax(monkeypatch):
    historical_package(monkeypatch)
    from components import preload
    # Current delivery tests execute the bundle scripts separately. This test
    # covers component prerequisite scripts without relying on a historical bundle.
    monkeypatch.setattr(preload, 'screen_bundle', lambda: None)
    monkeypatch.setattr(preload, 'screen_preflight', lambda ctx: None)
    scripts = []
    def capture(ctx, code, sudo=False, python=None):
        compile(code, '<remote preflight>', 'exec')
        scripts.append((code, sudo))
        if 'import ast, jinja2' in code:
            assert python == '/home/test/klippy-env/bin/python'
        return ''
    monkeypatch.setattr(preflight, 'remote', capture)
    monkeypatch.setattr(preflight, 'config_plan', lambda ctx: ({'printer.cfg': '[wmp_recovery]\n'}, '[wmp_recovery]\n'))
    ctx = NS(config_only=False, user='test', ssh=lambda: None, sftp=lambda: None,
             moonraker=lambda path: json.dumps({'result': {'webcams': []}}))
    for check in (preflight.config, preflight.material, preflight.touchscreen, preflight.preload):
        check(ctx)
    assert any(sudo for _, sudo in scripts)
    assert any('TemporaryDirectory' in code for code, _ in scripts)


@pytest.mark.parametrize('modified', [False, True])
def test_native_preflight_uses_real_c_guards(monkeypatch, tmp_path, modified):
    historical_package(monkeypatch)
    # This harness emulates only the old C identify port on the local CPU.
    # Bundle selection/dependency checks have separate real-ELF packaging tests.
    from components import preload
    monkeypatch.setattr(preload, 'screen_bundle', lambda: None)
    monkeypatch.setattr(preload, 'screen_preflight', lambda ctx: None)
    elf = ROOT / 'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'
    if not elf.exists() or not shutil.which('gcc'):
        pytest.skip('local vendor ELF and gcc required')
    if modified:
        changed = tmp_path / 'changed-client'
        shutil.copyfile(elf, changed)
        with changed.open('r+b') as file:
            file.seek(0x61a9a8 - 0x400000)
            byte = file.read(1)
            file.seek(-1, 1)
            file.write(bytes([byte[0] ^ 1]))
        elf = changed
    monkeypatch.setattr(preflight, 'require_paths', lambda *args, **kwargs: None)
    def run_locally(ctx, code, sudo=False):
        code = code.replace("'/home/test/TM_T1/bin/client'", repr(str(elf)))
        result = subprocess.run(['python3', '-'], input=code, capture_output=True, text=True)
        if result.returncode:
            raise deploy.DeployError(result.stderr)
        return result.stdout
    monkeypatch.setattr(preflight, 'remote', run_locally)
    ctx = NS(user='test', ssh=lambda: None, sftp=lambda: None, DeployError=deploy.DeployError)
    if modified:
        with pytest.raises(deploy.DeployError, match='unsupported or modified client'):
            preflight.preload(ctx)
    else:
        preflight.preload(ctx)


def planned(monkeypatch, files):
    texts = {name: text for name, text in files.items() if name.endswith('.cfg')}
    monkeypatch.setattr(preflight, 'config_plan', lambda ctx: (texts, '\n'.join(texts.values())))
    return NS(user='test', ssh=lambda: None, sftp=lambda: None, DeployError=deploy.DeployError)


def test_actual_live_configuration_passes_syntax_preflight(monkeypatch):
    files = {p.name: p.read_text() for p in (ROOT / 'config/live').iterdir() if p.is_file()}
    files['timelapse.cfg'] = '[timelapse]\n'
    ctx = planned(monkeypatch, files)
    monkeypatch.setattr(preflight, 'require_paths', lambda *args, **kwargs: None)
    monkeypatch.setattr(preflight, 'remote', lambda ctx, code, **kwargs: exec(code, {}))
    preflight.config(ctx)


@pytest.mark.parametrize('broken', deploy.REGISTRY['material'].HELPERS)
@pytest.mark.parametrize('missing', [True, False])
def test_material_preflight_checks_all_helpers_before_remote_work(monkeypatch, tmp_path, broken, missing):
    directory = tmp_path / 'klipper_extras'
    directory.mkdir()
    for name in deploy.REGISTRY['material'].HELPERS:
        if missing and name == broken:
            continue
        (directory / name).write_text('invalid python !' if name == broken else 'value = 1\n')
    monkeypatch.setattr(preflight, 'ROOT', tmp_path)
    monkeypatch.setattr(preflight, 'remote', lambda *a, **kw: pytest.fail('remote work before validating sources'))
    ctx = NS(user='test', ssh=lambda: None, sftp=lambda: None)
    with pytest.raises(FileNotFoundError if missing else SyntaxError):
        preflight.material(ctx)


def test_planned_screen_config_checks_macros_through_planned_includes():
    directory = '/home/printer/printer_data/config'
    texts = {path.name: path.read_text()
             for path in (preflight.ROOT / 'config/live').glob('*.cfg')}
    macros = texts.pop('macros.cfg')
    texts['managed/macros.cfg'] = macros
    texts['printer.cfg'] = texts['printer.cfg'].replace(
        '[include macros.cfg]', f'[include {directory}/managed/*.cfg]')
    preflight.verify_planned_screen_config(directory, texts)

    texts['managed/macros.cfg'] = macros.replace(
        '[gcode_macro _WMP_RECOVERY_BEGIN]', '[gcode_macro _WMP_RECOVERY_BEGIN_OTHER]')
    with pytest.raises(ValueError, match='required active macro missing: .*_WMP_RECOVERY_BEGIN'):
        preflight.verify_planned_screen_config(directory, texts)


class WindowsCwdPath(type(Path())):
    """Local path whose absolute() adds the current drive to rooted paths, as on Windows."""
    def absolute(self):
        if str(self).startswith('/home/t13dp/'):
            return PureWindowsPath('G:' + str(self).replace('/', '\\'))
        return super().absolute()


def test_planned_screen_config_uses_posix_printer_paths_from_windows(monkeypatch):
    import ntpath
    import preload_bundle
    monkeypatch.setattr(preload_bundle, 'Path', WindowsCwdPath)
    monkeypatch.setattr(preflight, 'os', NS(path=ntpath))
    directory = '/home/t13dp/printer_data/config'
    texts = {path.name: path.read_text()
             for path in (preflight.ROOT / 'config/live').glob('*.cfg')}
    texts['managed/macros.cfg'] = texts.pop('macros.cfg')
    texts['printer.cfg'] = texts['printer.cfg'].replace(
        '[include macros.cfg]', f'[include {directory}/managed/*.cfg]')
    preflight.verify_planned_screen_config(directory, texts)

    texts['managed/macros.cfg'] = texts['managed/macros.cfg'].replace(
        '[gcode_macro _WMP_RECOVERY_BEGIN]', '[gcode_macro _WMP_RECOVERY_BEGIN_OTHER]')
    with pytest.raises(ValueError, match='required active macro missing: .*_WMP_RECOVERY_BEGIN'):
        preflight.verify_planned_screen_config(directory, texts)


def test_material_preflight_parses_helpers_with_klipper_interpreter(monkeypatch):
    scripts = []
    monkeypatch.setattr(preflight, 'require_paths', lambda *a, **kw: None)
    def capture(ctx, code, python=None):
        scripts.append((code, python))
        # Execute the emitted validation rather than merely inspect strings.
        exec(compile(code, '<material preflight>', 'exec'), {})
    monkeypatch.setattr(preflight, 'remote', capture)
    ctx = NS(user='test', ssh=lambda: None, sftp=lambda: None)
    preflight.material(ctx)
    assert len(scripts) == 1
    code, interpreter = scripts[0]
    assert interpreter == '/home/test/klippy-env/bin/python'
    for name in deploy.REGISTRY['material'].HELPERS:
        assert repr((ROOT / 'klipper_extras' / name).read_text()) in code


def test_remote_template_validation_uses_config_option_boundaries(monkeypatch):
    files = {p.name: p.read_text() for p in (ROOT / 'config/live').iterdir() if p.is_file()}
    files['timelapse.cfg'] = '''[gcode_macro USER_MACRO]
gcode:
    M118 ready
    ; a config comment containing {} is not a Jinja expression
variable_settings: {}
'''
    ctx = planned(monkeypatch, files)
    monkeypatch.setattr(preflight, 'require_paths', lambda *args, **kwargs: None)
    monkeypatch.setattr(preflight, 'remote', lambda ctx, code, **kwargs: exec(code, {}))
    preflight.config(ctx)
