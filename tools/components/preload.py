"""Component: LD_PRELOAD libraries for the touchscreen `client`. Needs SSH + sudo.

Builds the C fixes on the printer (or copies the native screen package on the
1.1.13 client), stages and verifies them, then publishes ~/wmp/lib/libwmp_*.so,
~/wmp/client_gate.py, ~/wmp/client-gate.json and the drop-in
/etc/systemd/system/makerbase-client.service.d/wmp-preload.conf. The drop-in
keeps Wants/After=klipper.service and runs the gate as a non-fatal
ExecStartPre: it writes LD_PRELOAD and the WMP_* variables to
/run/wmp-client.env only when the client still has the SHA-256 recorded at
install, and an empty file otherwise, so after a vendor firmware update the
stock screen starts without WM+. Install restarts the screen and Klipper.
Uninstall restores the original files, removes the environment file and
restarts the stock screen.
"""
import glob
import os
import posixpath
import json
import hashlib
import time
import re
import subprocess
from pathlib import Path
import preload_bundle

from .touchscreen import run, shq

NAME = "preload"
DESCRIPTION = "Touchscreen fixes and head-configuration protection"
NEEDS_SSH = True
NEEDS_SUDO = True
RESTART_AFTER = None
RESTARTS_BACKEND = True

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "client-preload")
DROPIN = "/etc/systemd/system/makerbase-client.service.d/wmp-preload.conf"
DEFAULTS_DROPIN = "/etc/systemd/system/klipper.service.d/wmp-defaults.conf"
SERVICE = "makerbase-client.service"


def release_identity(root):
    """Identity of the installed checkout, separate from the sealed UI artifact."""
    def git(*args):
        return subprocess.check_output(['git', '-C', str(root), *args],
                                       stderr=subprocess.DEVNULL, text=True).strip()
    try:
        if Path(git('rev-parse', '--show-toplevel')).resolve() != Path(root).resolve():
            return ''  # A source archive inside another checkout is not that release.
        commit = git('rev-parse', '--short=8', 'HEAD')
        dirty = bool(git('status', '--porcelain', '--untracked-files=no'))
        try:
            tag = git('describe', '--tags', '--exact-match', 'HEAD')
        except subprocess.CalledProcessError:
            tag = ''
        if tag and not dirty:
            return tag
        try:
            branch = tag or git('symbolic-ref', '--quiet', '--short', 'HEAD')
        except subprocess.CalledProcessError:
            branch = 'detached'
        return branch + '@' + commit + ('+modified' if dirty else '')
    except (OSError, subprocess.CalledProcessError):
        return ''  # Archive installs retain the immutable UI build identity.


def sources():
    out = []
    for d in sorted(glob.glob(os.path.join(SRC, "*", ""))):
        cs = glob.glob(os.path.join(d, "*.c"))
        if len(cs) == 1:
            out.append((os.path.basename(os.path.dirname(d)), cs[0]))
    return out


def _printer_home(ctx):
    return "/home/%s" % ctx.user


def _home(ctx):
    return "/home/%s/wmp" % ctx.user


def _printer_info(ctx):
    info = json.loads(ctx.moonraker('/printer/info'))['result']
    if not isinstance(info, dict):
        raise ValueError('invalid printer information')
    return info


def _restart(ctx, c, expected_guard=True, repair_markers=False):
    try:
        before = _printer_info(ctx)
    except Exception:
        before = {}
        observe = getattr(ctx, 'backend_service_status', None)
        if observe is not None:
            try:
                service = observe()
                if service.get('LoadState') == 'loaded':
                    pid = int(service['MainPID'])
                    if pid > 0 or (pid == 0 and service.get('ActiveState') in ('inactive', 'failed')):
                        before['process_id'] = pid
            except (OSError, ValueError, KeyError, ctx.DeployError):
                pass
    _checked(ctx, c, "systemctl daemon-reload && systemctl stop %s" % SERVICE, sudo=True)
    if repair_markers:
        changed = json.loads(_helper(ctx, c,
            "print(json.dumps(repair_recovery_marker_access(%r)))" % _printer_home(ctx), sudo=True))
        for path in changed:
            print('Restored recovery marker read access: ' + path)
    # Managed client startup deliberately does not restart Klipper. Deployment
    # owns this explicit process restart, including rollback to the prior generation.
    # FIRMWARE_RESTART only rebuilds Printer in the retained Python process;
    # imported helper modules remain cached and would keep running old code.
    # A lost acknowledgement may follow dispatch: observe, never repeat it.
    try:
        _checked(ctx, c, 'systemctl restart klipper.service', sudo=True)
    except Exception:
        pass
    _checked(ctx, c, "systemctl start %s" % SERVICE, sudo=True)
    if expected_guard is None:
        # Recovery restored these bytes before restarting. Verify that intended
        # service policy, rather than requiring the just-removed candidate guard.
        expected_guard = _helper(ctx, c,
            "print('1' if 'libwmp_head-config-guard.so' in installed_screen_environment(%r,%r).get('LD_PRELOAD','') else '0')"
            % (_home(ctx)+'/lib', DROPIN),
            sudo=True) == '1'
    if expected_guard:
        verify_guard(ctx)
    else:
        verify_stock_client(ctx)
    # Legacy clients may additionally restart Klipper during startup. An old
    # Ready reply or internal startup transition proves no module reload; require a new PID.
    transitioned = False
    deadline = time.monotonic() + 120
    ready_samples = 0
    last = 'waiting for the explicitly requested Klipper restart'
    while time.monotonic() < deadline:
        time.sleep(2)
        try:
            out, _, rc = run(c, "systemctl is-active %s" % SERVICE, stream=False, timeout=10)
        except Exception as error:
            # This query is read-only. A lost SSH channel says nothing about
            # whether the already-dispatched restart succeeded. Reconnect only
            # for observation; never resend stop/start/restart here.
            ready_samples = 0
            last = 'service observation unavailable: ' + str(error)
            try:
                c = ctx.reconnect_ssh()
            except Exception as reconnect_error:
                last = 'service observation reconnect failed: ' + str(reconnect_error)
            continue
        if out.strip() == 'failed':
            raise ctx.DeployError("%s failed during startup" % SERVICE)
        try:
            info = _printer_info(ctx)
            state = info.get('state')
            transitioned = transitioned or (
                type(before.get('process_id')) is int and before['process_id'] >= 0
                and type(info.get('process_id')) is int and info['process_id'] > 0
                and before['process_id'] != info['process_id'])
            last = str(info.get('state_message') or state or 'unknown backend state')
            unchanged_error = (state in ('error', 'shutdown') and state == before.get('state')
                               and info.get('state_message') == before.get('state_message'))
            if rc == 0 and out.strip() == 'active' and (state == 'ready' or unchanged_error) and transitioned:
                ready_samples += 1
                if ready_samples >= 2:
                    ctx.preload_backend_ready = state == 'ready'
                    if ctx.preload_backend_ready:
                        print('Touchscreen active and Klipper Ready after process restart')
                    else:
                        print('Touchscreen active and new Klipper process verified; pre-existing backend %s remains: %s. Runtime protocols are not verified.' % (state, last))
                    return
            else:
                ready_samples = 0
        except (ValueError, KeyError, OSError) as error:
            # Loss of observation is not evidence that Klipper restarted.
            # Otherwise two replies from the old Ready process can falsely
            # complete the installer before the client's delayed restart.
            ready_samples = 0
            last = 'backend unavailable: ' + str(error)
    raise ctx.DeployError('Touchscreen restart did not reach verified Klipper Ready: ' + last)


BACKEND_CONTRACT_PATH = 'client-preload/unified-ui/native/backend_contract.json'


def backend_contract(root=None):
    """Read the paired delivery contract, never infer optional APIs as required."""
    value = json.loads((Path(ROOT if root is None else root) / BACKEND_CONTRACT_PATH).read_text(encoding='utf-8'))
    if (not isinstance(value, dict) or set(value) != {'version', 'required', 'optional',
            'backend_owned_commands'} or type(value['version']) is not int or value['version'] != 1):
        raise ValueError('Invalid delivered backend contract schema')
    for group in ('required', 'optional'):
        expected = {'wm_material', 'wmp_recovery'} | ({'commands'} if group == 'required' else set())
        if not isinstance(value[group], dict) or set(value[group]) != expected:
            raise ValueError('Invalid backend contract ' + group + ' group')
        for owner in ('wm_material', 'wmp_recovery'):
            fields = value[group][owner]
            if not isinstance(fields, dict) or (group == 'required' and not fields) or any(not isinstance(name, str) or
                    not re.fullmatch(r'[a-z][a-z0-9_]*(?:\.[a-z][a-z0-9_]*)?', name) or
                    type(version) is not int or version <= 0 for name, version in fields.items()):
                raise ValueError('Invalid backend contract protocol declaration')
            if group == 'optional' and fields.keys() & value['required'][owner].keys():
                raise ValueError('Backend protocol cannot be both required and optional')
    commands = value['required']['commands']
    if not isinstance(commands, list) or not commands or any(not isinstance(name, str) or
            not re.fullmatch(r'[A-Z_][A-Z0-9_]*', name) for name in commands) or len(set(commands)) != len(commands):
        raise ValueError('Invalid backend contract commands')
    names = value['backend_owned_commands']
    if not isinstance(names, list) or any(not isinstance(name, str) or name not in commands for name in names) or len(set(names)) != len(names):
        raise ValueError('Invalid backend-owned contract declarations')
    return value


def backend_mismatch(ctx):
    """Describe how the restarted backend differs from the screen's contract, or None.

    Read-only and advisory: the screen and the helpers come from the same
    checkout, so a difference is reported for diagnosis and never rolls back.
    """
    try:
        contract = backend_contract()
        response=json.loads(ctx.moonraker('/printer/objects/query?wm_material&wmp_recovery&gcode'))
        status=response['result']['status']
        commands=status['gcode']['commands']
        missing=[]
        for owner in ('wm_material', 'wmp_recovery'):
            for path, version in contract['required'][owner].items():
                actual = status[owner]
                for key in path.split('.'):
                    actual = actual.get(key) if isinstance(actual, dict) else None
                if type(actual) is not int or actual != version:
                    missing.append((path if owner == 'wm_material' else owner + '.' + path) + '=' + str(version))
        missing += ['command ' + name for name in contract['required']['commands'] if name not in commands]
        return ', '.join(missing) or None
    except (ValueError, KeyError, TypeError, OSError, ctx.DeployError) as error:
        return 'backend status unavailable: ' + str(error)


def preflight(ctx):
    import preflight as checks
    checks.preload(ctx)


def screen_bundle():
    return preload_bundle.load_bundle(ROOT)


def _client(ctx):
    return '/home/'+ctx.user+'/TM_T1/bin/client'


def screen_preflight(ctx):
    home = _home(ctx)
    defaults = {'helper': home + '/factory_defaults.py', 'dropin': DEFAULTS_DROPIN}
    script = preload_bundle.preflight_script(
        ROOT, _client(ctx), ownership_paths=(home + '/lib', DROPIN, defaults))
    if script:
        import preflight as checks
        checks.remote(ctx, script, sudo=True)


def _checked(ctx,c,command,**kwargs):
    out,err,code=run(c,command,stream=False,**kwargs)
    if code:raise ctx.DeployError(err or out or 'preload staging command failed')
    return out.strip()


def _helper(ctx,c,body,sudo=False):
    import kept_copy
    code=(Path(kept_copy.__file__).read_text(encoding='utf-8')+'\n'
          +Path(preload_bundle.__file__).read_text(encoding='utf-8')+'\n'+body)
    return _checked(ctx,c,'printf %s '+shq(code)+' | python3 -',sudo=sudo)


def verify_guard(ctx):
    import preflight as checks
    from verify_head_guard import guard_profiles
    source = os.path.join(ROOT, 'client-preload/head-config-guard/wmp_head_config_guard.c')
    with open(source, encoding='utf-8') as stream:
        profiles = guard_profiles(stream.read())
    with open(os.path.join(ROOT, 'tools/verify_head_guard.py'), encoding='utf-8') as stream:
        verifier = stream.read()
    checks.remote(ctx, verifier + '\nresult = wait_for_guard(%r, %r)\n'
                  'print("Head guard verified for screen pid %%s (client %%s)" %% '
                  '(result["pid"], result["version"]))\n' %
                  ('/home/' + ctx.user, profiles), sudo=True)


def verify_stock_client(ctx):
    import preflight as checks
    code = """import os, subprocess, time
from pathlib import Path
home = HOME
for attempt in range(30):
    pids = subprocess.run(['pidof', 'client'], stdout=subprocess.PIPE, text=True, timeout=5).stdout.split()
    if len(pids) == 1 and pids[0].isdigit():
        proc = Path('/proc') / pids[0]
        try:
            start = (proc/'stat').read_text().rsplit(')',1)[1].split()[19]
            executable = os.path.realpath(proc/'exe')
            mappings = (proc/'maps').read_text()
            if executable != home + '/TM_T1/bin/client':
                raise ValueError('Restored screen executable differs from installed client')
            if home + '/wmp/lib/libwmp_' in mappings:
                raise ValueError('Removed WM+ libraries remain mapped in restored screen')
            if start == (proc/'stat').read_text().rsplit(')',1)[1].split()[19]:
                print('Restored stock screen process verified: ' + pids[0])
                break
        except FileNotFoundError:
            pass
    time.sleep(1)
else:
    raise ValueError('Restored stock screen process did not stabilize')
""".replace('HOME', repr(_printer_home(ctx)))
    checks.remote(ctx, code, sudo=True)


def install(ctx):
    try:bundle=screen_bundle()  # Validate local sealed bytes BEFORE any remote mutation.
    except (ValueError,OSError) as error:raise ctx.DeployError('invalid screen bundle: '+str(error)) from error
    c=ctx.ssh();sftp=ctx.sftp();home=_home(ctx)
    _checked(ctx,c,'mkdir -p '+shq(home))
    stage=_checked(ctx,c,'mktemp -d '+shq(home+'/preload-stage-XXXXXX'))
    receipt={'kind':'preload-stage','stage':stage,'phase':'staging'}
    completed=False;screen_selected=False;publication_attempted=False;restart_attempted=False
    try:
        outputs={}
        for name,path in sources():
            relative='client-preload/%s/%s'%(name,os.path.basename(path))
            remote=stage+'/'+relative
            _checked(ctx,c,'mkdir -p '+shq(posixpath.dirname(remote)))
            sftp.put(path,remote)
            _helper(ctx,c,"assert digest(%r)==%r, 'staged C source changed'"%(remote,hashlib.sha256(Path(path).read_bytes()).hexdigest()))
            lib='libwmp_%s.so'%name;output=stage+'/'+lib
            use_screen=False
            if name=='openace-compat' and bundle is not None:
                location=preload_bundle.bundle_relative(ROOT)
                directory=Path(ROOT)/location
                _checked(ctx,c,'mkdir -p '+shq(stage+'/'+location))
                for filename in ('bundle.json',bundle['artifact']['file']):
                    sftp.put(str(directory/filename),stage+'/'+location+'/'+filename)
                use_screen=_helper(ctx,c,"print('1' if select_delivery(%r,%r) else '0')"%(stage,_client(ctx)))=='1'
                if not use_screen and location==preload_bundle.CURRENT_BUNDLE:
                    raise ctx.DeployError('The WM+ screen package is for touchscreen client 1.1.13; this printer runs a different client')
            if use_screen:
                screen_selected=True
                _checked(ctx,c,'cp '+shq(stage+'/'+location+'/'+bundle['artifact']['file'])+' '+shq(output))
                _helper(ctx,c,"assert digest(%r)==%r, 'staged output hash changed'"%(output,bundle['artifact']['sha256']))
            else:
                _checked(ctx,c,'gcc -shared -fPIC -O2 -Wall -pthread -o '+shq(output)+' '+shq(remote)+' -ldl')
            outputs[lib]=dict(file=lib,sha256=_helper(ctx,c,'print(digest(%r))'%output))
        _helper(ctx,c,"Path(%r).write_text(%r)"%(stage+'/outputs.json',json.dumps(outputs)))
        if ctx.printing_now():raise ctx.DeployError('A print started or paused during staging; no preload files were activated')
        screen_env = {}
        identity = release_identity(ROOT)
        if identity:
            screen_env['WMP_RELEASE_IDENTITY'] = identity
        start_backend = screen_selected and location == preload_bundle.CURRENT_BUNDLE
        defaults_paths = None
        if start_backend:
            defaults_source = Path(ROOT) / 'tools/factory_defaults.py'
            sftp.put(str(defaults_source), stage + '/factory_defaults.py')
            _helper(ctx,c,"assert digest(%r)==%r, 'staged defaults helper changed'" %
                    (stage + '/factory_defaults.py', hashlib.sha256(defaults_source.read_bytes()).hexdigest()))
            defaults_paths = {'helper': home + '/factory_defaults.py',
                              'dropin': DEFAULTS_DROPIN,
                              'home': _printer_home(ctx)}
        receipt = dict(receipt, phase='publication')
        publication_attempted = True
        # Only the publishing process can confirm it exited before writing
        # publication.json. A lost SSH reply still requires recovery from it.
        result = json.loads(_helper(ctx, c, """publication = Path(%r) / 'publication.json'
try:
    kept = []
    libs = publish_stage(%r,%r,%r,%r,start_backend=%r,defaults_paths=%r,require_guard=True,
                         client=%r,expected_client=%r,kept=kept)
    print(json.dumps({'libs': libs, 'kept': kept}))
except Exception as error:
    if publication.exists() or publication.is_symlink():
        raise
    print(json.dumps({'refused_before_publication': str(error)}))
""" % (stage, stage, home+'/lib', DROPIN, screen_env, start_backend, defaults_paths,
       _client(ctx), bundle['profile']['sha256'] if screen_selected else None), sudo=True))
        if isinstance(result, dict) and 'refused_before_publication' in result:
            publication_attempted = False
            raise ctx.DeployError(result['refused_before_publication'])
        import kept_copy
        for name, copy in result.get('kept', []):
            print(kept_copy.message(name, copy))
        restart_attempted=True
        _restart(ctx,c,repair_markers=True)
        if screen_selected and location==preload_bundle.CURRENT_BUNDLE and getattr(ctx, 'preload_backend_ready', True):
            mismatch = backend_mismatch(ctx)
            if mismatch:
                print('Warning: the screen expects backend features this Klipper does not report: ' + mismatch)
        completed=True
        print('Published preload set with '+('the native screen' if screen_selected else 'the C compat library'))
        status(ctx)
        return receipt
    except Exception as original:
        completed=False
        if publication_attempted:
            try:
                # A candidate client may already be running. Keep it stopped
                # while restoring the matching UI and backend generations.
                if restart_attempted:
                    _checked(ctx,c,'systemctl stop '+SERVICE,sudo=True)
                _helper(ctx,c,'restore_publication(%r)'%stage,sudo=True)
                rollback_backend = getattr(ctx, 'rollback_backend', None)
                if rollback_backend is not None:
                    rollback_backend(service_stopped=restart_attempted)
                if restart_attempted:_restart(ctx,c,expected_guard=None)
            except Exception as repair:
                rollback_backend = getattr(ctx, 'rollback_backend', None)
                if rollback_backend is not None:
                    rollback_backend.blocked = True
                raise ctx.DeployError(str(original)+'; rollback/service recovery unconfirmed: '+str(repair)
                                      +'. Run the install again: it publishes a complete set over this one ('+stage+').') from original
        raise
    finally:
        # deploy.py keeps the stage until every component succeeded, so a later
        # failure can still restore this publication; its cleanup removes it.
        if completed and getattr(ctx,'rollback_backend',None) is None:_checked(ctx,c,'rm -rf -- '+shq(stage))


def rollback(ctx, receipt):
    """Restore preload files with the client stopped; caller restores backend next."""
    import re
    stage=receipt.get('stage') if isinstance(receipt,dict) else None
    if (not isinstance(stage,str) or receipt.get('kind')!='preload-stage'
            or not re.fullmatch(re.escape(_home(ctx))+r'/preload-stage-[A-Za-z0-9]+',stage)):
        raise ctx.DeployError('Invalid preload recovery stage')
    phase=receipt.get('phase','publication')  # Legacy receipts require full recovery.
    if phase not in ('staging','publication'):
        raise ctx.DeployError('Invalid preload recovery phase')
    c=ctx.ssh()
    if phase=='staging':
        _helper(ctx,c,"p=Path(%r);assert p.is_dir() and not p.is_symlink(), 'invalid preload staging directory';j=p/'publication.json';assert not j.exists() and not j.is_symlink(), 'staging receipt conflicts with publication journal'"%stage,sudo=True)
        return
    _helper(ctx,c,"assert (Path(%r)/'publication.json').is_file(), 'preload recovery journal missing'"%stage,sudo=True)
    _checked(ctx,c,'systemctl stop '+SERVICE,sudo=True)
    _helper(ctx,c,'restore_publication(%r)'%stage,sudo=True)


def finish_recovery(ctx):
    _restart(ctx,ctx.ssh(),expected_guard=None)


def recover(ctx, stage):
    """Restore an interrupted preload publication from its printer-side stage."""
    rollback(ctx,{'kind':'preload-stage','stage':stage,'phase':'publication'})
    finish_recovery(ctx)


def preflight_uninstall(ctx):
    c=ctx.ssh()
    defaults={'helper':_home(ctx)+'/factory_defaults.py','dropin':DEFAULTS_DROPIN}
    _helper(ctx,c,"lib=Path(%r);drop=Path(%r);defaults=%r\nrestore_preload_factory(lib,drop,defaults,dry_run=True)" % (
        _home(ctx)+'/lib',DROPIN,defaults),sudo=True)


def uninstall(ctx):
    c = ctx.ssh()
    defaults={'helper':_home(ctx)+'/factory_defaults.py','dropin':DEFAULTS_DROPIN}
    # The service is stopped before unlinking/replacing mapped libraries.
    _checked(ctx,c,'systemctl stop '+SERVICE,sudo=True)
    output=_helper(ctx,c,'kept=[]\nrestore_preload_factory(%r,%r,%r,kept=kept)\nPath(%r).unlink(missing_ok=True)\nprint(json.dumps(kept))' % (
        _home(ctx)+'/lib',DROPIN,defaults,preload_bundle.CLIENT_ENV_FILE),sudo=True)
    import kept_copy
    lines=[line for line in (output or '').splitlines() if line.strip()]
    for name, copy in (json.loads(lines[-1]) if lines and lines[-1].startswith('[') else []):
        print(kept_copy.removal_message(name, copy))
    _restart(ctx, c, expected_guard=False)
    ctx.backend_restore_verified=True
    print("Restored original screen resources; restarted and verified the stock screen.")


def status(ctx):
    c = ctx.ssh()
    out, _, _ = run(c, "cat %s 2>/dev/null" % DROPIN, stream=False)
    print("Service override: %s" % (out.strip().replace("\n", " ") if out.strip() else "absent"))
    out, _, _ = run(c, "ls %s/lib/libwmp_*.so 2>/dev/null" % _home(ctx), stream=False)
    print("Library files:    %s" % (out.strip().replace("\n", " ") or "none"))
    pid, _, _ = run(c, "pidof client", stream=False)
    pid = pid.strip().split()[0] if pid.strip() else ""
    print("Screen process:   %s" % ("pid " + pid if pid else "not running"))
    out, _, _ = run(c, "[ -n %s ] && grep -o '/home/[^ ]*libwmp_[^ ]*' /proc/%s/maps | sort -u" %
                    (shq(pid), shq(pid)), sudo=True, stream=False)
    print("Loaded libraries: %s" % (out.strip().replace("\n", " ") or "none"))
    try:bundle=screen_bundle()
    except (ValueError,OSError) as error:
        print('native-screen: invalid local package; application unconfirmed: '+str(error));bundle=None
    if bundle is not None:
        installed=_helper(ctx,c,"p=Path(%r);print(digest(p) if p.is_file() else 'absent')"%(_home(ctx)+'/lib/libwmp_openace-compat.so'))
        print('native-screen: installed artifact '+('matches bundle.json' if installed==bundle['artifact']['sha256'] else 'absent/different (legacy C or another build)'))
    for label, path in (("head-config-guard", "/tmp/wmp_head-config-guard.log"),
                        ("case-light", "/tmp/wmp_case-light.log"),
                        ("wifi-fix", "/tmp/wmp_wififix.log"),
                        ("fan-fix", "/tmp/wmp_fanfix.log"),
                        ("recovery-fix", "/tmp/wmp_recoveryfix.log"),
                        ("openace-compat", "/tmp/wmp_openace_compat.log")):
        if label=='openace-compat' and bundle is not None and preload_bundle.bundle_relative(ROOT)==preload_bundle.CURRENT_BUNDLE:
            continue  # The native screen writes /tmp/wmp_openace_screen_<pid>.log instead.
        if pid:
            command = "grep -F %s %s 2>/dev/null | tail -n 1" % (shq("[pid %s]" % pid), path)
            out, _, _ = run(c, command, stream=False)
        else:
            out = ""
        result = out.strip() or "no log entry for the running screen process; patch application is unconfirmed"
        print(("%-14s" % (label + ":")) + result)


def cleanup(ctx, action):
    """Remove this component's attempt state and WM+ leftovers ('install'), or its baseline ('uninstall')."""
    import printer_cleanup
    return printer_cleanup.run(ctx, NAME, action)
