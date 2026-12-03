"""Install, remove, or check Wondermaker+ components.

Components:
    config       Printer configuration and required recovery/light helpers.
    material     Material settings for filament unloading.
    moonraker    Moonraker status and HTTP error patches.
    preload      Touchscreen: native screen, head protection, Wi-Fi, fan, recovery and light fixes.
    touchscreen  Clickable printer screen in Fluidd.
    shaper       Current upstream Klipper input shaper and resonance test.

Examples (run on your computer):
    uv run --with paramiko --with jinja2 python tools/deploy.py install preload
    uv run --with paramiko --with jinja2 python tools/deploy.py install all --preflight-only
    uv run --with paramiko python tools/deploy.py status
    uv run --with paramiko python tools/deploy.py uninstall all

Set WMP_PRINTER, WMP_USER, and WMP_PASS in .env or your environment.
Everything uses SSH; preload, moonraker, touchscreen and shaper also need sudo.
Installing config, material or preload installs all three plus moonraker and
the touchscreen bridge (/wmp-screen/ in Fluidd's nginx site).

Install order: refuse while a print is running or paused (and when the
printer API cannot say), check every component without writing, publish
each component while keeping a rollback list, restart the screen and
Klipper, check the head-config guard and Klipper Ready, and roll back
everything on failure. --no-restart defers only the final Klipper restart;
preload installation still restarts the screen and Klipper.
"""
import argparse
import json
import os
import re
from pathlib import Path
import sys
import time
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from local_env import configure_ssh_client, require  # noqa: E402
from components import REGISTRY, ORDER  # noqa: E402

RECOVERABLE = ('config', 'moonraker', 'preload', 'touchscreen')


class DeployError(Exception):
    pass


class BackendRollback:
    """In-memory reverse list of published components, replayed if the install fails."""
    def __init__(self, ctx):
        self.ctx = ctx
        self.pending = []
        self.blocked = False
        self.restart_component = None

    def record(self, component, receipt):
        if component.NAME in ('config', 'material', 'touchscreen', 'moonraker', 'preload', 'shaper') and receipt is not None:
            self.pending.append((component, receipt))

    def __call__(self, *, service_stopped=False):
        if not self.pending and self.restart_component is None:
            return
        if self.blocked:
            raise DeployError('Component recovery is unconfirmed; backend files retained for inspection.')
        # Validate the whole reverse dependency plan before its first mutation.
        for component, receipt in self.pending:
            if receipt is None or not callable(getattr(component, 'rollback', None)):
                raise DeployError('Automatic recovery unavailable for component: ' + component.NAME)
        while self.pending:
            if (self.pending[-1][0].NAME != 'moonraker'
                    and not service_stopped and self.ctx.printing_now()):
                raise DeployError('Printer became active; backend rollback deferred until idle.')
            component, receipt = self.pending[-1]
            if component.NAME == 'preload':
                self.restart_component = component
            component.rollback(self.ctx, receipt)
            self.pending.pop()
        if self.restart_component is not None:
            if not service_stopped and self.ctx.printing_now():
                raise DeployError('Printer became active; restored-service restart deferred.')
            self.restart_component.finish_recovery(self.ctx)
            self.restart_component = None
        print('Restored earlier receipted component publications.')


def cleanup_printer(ctx, components, action):
    """Delete WM+ attempt state and leftovers; never fails the install it follows."""
    for component in components:
        cleanup = getattr(component, 'cleanup', None)
        if cleanup is None:
            continue
        try:
            cleanup(ctx, action)
        except Exception as error:
            print('!! %s: cleanup of WM+ backups and staging failed: %s' % (component.NAME, error), file=sys.stderr)


WMP_HOME_FIX = '''
import os
from pathlib import Path
home = Path(%r)
info = home.stat()
for directory in (home / 'wmp', home / 'wmp' / 'backups'):
    if directory.is_dir() and not directory.is_symlink():
        state = directory.stat()
        if (state.st_uid, state.st_gid) != (info.st_uid, info.st_gid):
            os.chown(directory, info.st_uid, info.st_gid)
'''


def prepare_home(ctx):
    """Create ~/wmp as the printer user before any root-run step.

    Root-run steps write only inside their own subdirectories. A ~/wmp that an
    earlier build created as root is handed back to the printer user.
    """
    import preflight as checks
    if not getattr(ctx, 'user', None):
        ctx.ssh()
    home = '/home/' + ctx.user
    checks.remote(ctx, 'import os\nos.makedirs(%r, exist_ok=True)\n' % (home + '/wmp'), quiet=True)
    checks.remote(ctx, WMP_HOME_FIX % home, sudo=True, quiet=True)


def recover_interrupted(ctx):
    """Finish or undo operations an earlier run left interrupted, before anything else."""
    for name in ORDER:
        component = REGISTRY.get(name)
        finder = getattr(component, 'interrupted', None)
        if finder is None:
            continue
        for journal in finder(ctx):
            print('=== %s: recovering an interrupted earlier operation%s'
                  % (name, ' (' + journal + ')' if journal else ''))
            component.recover(ctx, journal)


# Uninstalling a component also removes what depends on it: config uses the
# material helpers, and the WM+ screen (preload) uses the configuration.
UNINSTALL_DEPENDENTS = {'material': ('config',), 'config': ('preload',)}


def recover_backend(ctx):
    try:
        ctx.rollback_backend()
        return True
    except Exception as error:
        print('!! Backend rollback unconfirmed: ' + str(error), file=sys.stderr)
        return False


class Context:
    DeployError = DeployError

    def __init__(self, args):
        self.host = os.environ.get("WMP_PRINTER")
        self.user = os.environ.get("WMP_USER")
        self.password = os.environ.get("WMP_PASS")
        self.no_restart = getattr(args, "no_restart", False)
        self.diff = getattr(args, "diff", False)
        self.preflight_only = getattr(args, "preflight_only", False)
        self._ssh = None
        self._sftp = None

    def ssh(self):
        if self._ssh is None:
            self.host = self.host or require("WMP_PRINTER")
            self.user = self.user or require("WMP_USER")
            self.password = self.password or require("WMP_PASS")
            try:
                import paramiko
            except ImportError:
                sys.exit("this component needs SSH: run with `uv run --with paramiko python tools/deploy.py ...`")
            c = paramiko.SSHClient()
            configure_ssh_client(c)
            c.connect(self.host, username=self.user, password=self.password,
                      timeout=20, allow_agent=False, look_for_keys=False)
            self._ssh = c
        return self._ssh

    def reconnect_ssh(self):
        """Replace a failed observation transport; never replay its command."""
        self.close()
        self._sftp = self._ssh = None
        return self.ssh()

    def sftp(self):
        if self._sftp is None:
            self._sftp = self.ssh().open_sftp()
        return self._sftp

    def close(self):
        if self._sftp:
            self._sftp.close()
        if self._ssh:
            self._ssh.close()

    def moonraker(self, path, post=False):
        self.host = self.host or require("WMP_PRINTER")
        req = urllib.request.Request("http://%s:7125%s" % (self.host, path),
                                     method="POST" if post else "GET")
        with urllib.request.urlopen(req, timeout=10) as r:
            return r.read().decode()

    def backend_service_status(self):
        from components.touchscreen import run
        out, err, rc = run(self.ssh(),
            'systemctl show klipper.service --property=LoadState --property=ActiveState '
            '--property=MainPID --property=ExecMainStartTimestampMonotonic',
            stream=False, timeout=10)
        if rc:
            raise DeployError('Cannot observe Klipper service: ' + err.strip())
        return dict(line.split('=', 1) for line in out.splitlines() if '=' in line)

    def printing_now(self):
        try:
            status = json.loads(self.moonraker("/printer/objects/query?print_stats&pause_resume&virtual_sdcard"))
            state = status['result']['status']['print_stats']['state']
            if state not in ('standby', 'complete', 'cancelled', 'error', 'printing', 'paused'):
                raise ValueError('print_stats.state is unsupported')
            objects = status['result']['status']
            self.print_admission_reason = ('print_stats.state=%s, pause_resume.is_paused=%r, virtual_sdcard.is_active=%r'
                % (state, objects.get('pause_resume', {}).get('is_paused'), objects.get('virtual_sdcard', {}).get('is_active')))
            return (state in ('printing', 'paused')
                    or objects.get('pause_resume', {}).get('is_paused') is True
                    or objects.get('virtual_sdcard', {}).get('is_active') is True)
        except Exception as exc:
            # Config repair is possible with Klipper stopped, but an unreachable
            # or ambiguous API must never be treated as evidence of an idle printer.
            try:
                state = json.loads(self.moonraker('/printer/info'))['result']['state']
            except Exception:
                state = None
            if state in ('error', 'shutdown'):
                return False
            try:
                service = self.backend_service_status()
                if (service.get('LoadState') == 'loaded'
                        and service.get('ActiveState') in ('inactive', 'failed')
                        and service.get('MainPID') == '0'):
                    return False
            except Exception:
                pass
            detail = ('missing status field ' + str(exc) if isinstance(exc, KeyError)
                      else 'print_stats response is not valid JSON' if isinstance(exc, json.JSONDecodeError)
                      else 'print_stats.state is unsupported' if isinstance(exc, ValueError)
                      else 'print_stats response has an invalid object structure' if isinstance(exc, TypeError)
                      else 'print_stats query failed: ' + type(exc).__name__)
            backend = state if state in ('ready', 'startup', 'disconnected') else 'unavailable or unsupported'
            raise DeployError('cannot establish that the printer is idle: %s; printer/info.state=%s; '
                              'SSH did not confirm a stopped Klipper service. Check the service before repair.'
                              % (detail, backend)) from exc

    def wait_for_backend(self, timeout=90.):
        """Allow the stock screen's startup restart to finish without retrying it."""
        deadline = time.monotonic() + timeout
        detail = 'backend is starting'
        while True:
            try:
                state = json.loads(self.moonraker('/printer/info'))['result']['state']
                # Error/shutdown permit repairs; Ready is not a prerequisite.
                if state in ('ready', 'error', 'shutdown'):
                    print('Backend state after screen restart: %s' % state)
                    return
                detail = 'backend state is %s' % state
            except (OSError, ValueError, KeyError) as error:
                detail = str(error)
            if time.monotonic() >= deadline:
                raise DeployError('Backend did not finish starting after the screen restart: %s. '
                                  'No additional controller restart was attempted.' % detail)
            time.sleep(1.)

    def restart_klipper(self):
        reload_modules = bool(
            {'config', 'material', 'shaper'} & (set(getattr(self, 'installing_components', ()))
                                             | set(getattr(self, 'removing_components', ()))))
        print('Restarting Klipper process...' if reload_modules else 'Restarting Klipper and its controllers...')
        try:
            before = json.loads(self.moonraker('/printer/info'))['result']
            if not isinstance(before, dict):
                before = {}
        except Exception:
            before = {}
        if reload_modules and type(before.get('process_id')) is not int:
            try:
                service = self.backend_service_status()
                if service.get('LoadState') == 'loaded':
                    before['process_id'] = int(service['MainPID'])
            except Exception:
                pass
        try:
            if reload_modules:
                from components.touchscreen import run
                run(self.ssh(), 'systemctl restart klipper.service', sudo=True, stream=False, timeout=45)
            else:
                self.moonraker("/printer/firmware_restart", post=True)
        except Exception:
            # A lost response can follow a successful dispatch. Observe that
            # attempt rather than sending a second restart command.
            pass
        transitioned = not reload_modules and before.get('state') in ('error', 'shutdown', 'startup')
        deadline = time.monotonic() + 120
        ready_samples = 0
        while time.monotonic() < deadline:
            time.sleep(2)
            try:
                info = json.loads(self.moonraker('/printer/info'))['result']
                state = info['state']
            except Exception:
                ready_samples = 0
                continue
            transitioned = transitioned or (not reload_modules and state == 'startup') or (
                before.get('process_id') is not None and info.get('process_id') is not None
                and before['process_id'] != info['process_id'])
            same_error = (type(before.get('process_id')) is int
                          and type(info.get('process_id')) is int
                          and info['process_id'] != before['process_id']
                          and state in ('error', 'shutdown') and state == before.get('state')
                          and info.get('state_message') == before.get('state_message'))
            if transitioned and (state == 'ready' or same_error):
                ready_samples += 1
                if ready_samples >= 2:
                    if state == 'ready':
                        print("Klipper is Ready after verified restart")
                    else:
                        print('Klipper restarted; existing backend %s remains: %s. '
                              'Files are activated, but printing requires correcting this error.'
                              % (state, info.get('state_message', 'see klippy.log')))
                    return True
            else:
                ready_samples = 0
        print("Klipper restart did not reach verified Ready. Check klippy.log before printing.", file=sys.stderr)
        return False


def resolve(names):
    if not names or names == ["all"]:
        return [REGISTRY[n] for n in ORDER]
    out = []
    for n in names:
        if n not in REGISTRY:
            sys.exit("unknown component %r (known: %s)" % (n, ", ".join(ORDER)))
        out.append(REGISTRY[n])
    return sorted(out, key=lambda m: ORDER.index(m.NAME))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0],
                                 formatter_class=argparse.RawDescriptionHelpFormatter,
                                 epilog=__doc__.split("\n", 1)[1].strip())
    ap.add_argument("action", choices=["status", "install", "uninstall", "list", "recover"])
    ap.add_argument('--journal', help='recover config, preload or touchscreen: the printer-side path the failed install printed')
    ap.add_argument("components", nargs="*",
                    help="components to act on, or all; status defaults to all")
    ap.add_argument("--no-restart", action="store_true", help="defer only the final Klipper restart; preload and moonraker component service restarts still run")
    ap.add_argument("--diff", action="store_true",
                    help="status config: show changed lines as well as filenames")
    ap.add_argument("--preflight-only", action="store_true",
                    help="check install/uninstall requirements without changing files or restarting services")
    args = ap.parse_args()
    if args.action == 'recover':
        if len(args.components) != 1 or args.components[0] not in RECOVERABLE:
            ap.error('Recovery requires one of: ' + ', '.join(RECOVERABLE))
        if (args.journal is None) != (args.components == ['moonraker']):
            ap.error('recover moonraker takes no --journal; recover config, preload and touchscreen need --journal PATH')
        if args.components == ['touchscreen'] and not re.fullmatch(r'/opt/wondermaker_plus-transactions/[0-9a-f]{32}\.json', args.journal):
            ap.error('Expected the touchscreen journal path printed by the installer')
        if args.no_restart or args.diff or args.preflight_only:
            ap.error('Recovery cannot be combined with installation or diff options')
    elif args.journal:
        ap.error('--journal is only valid with recovery')
    if args.preflight_only and args.action not in ("install","uninstall"):
        ap.error("--preflight-only is only valid with install/uninstall")

    if args.action == "list":
        for n in ORDER:
            m = REGISTRY[n]
            need = "SSH + sudo" if m.NEEDS_SUDO else ("SSH" if m.NEEDS_SSH else "Moonraker HTTP (stock printer)")
            print("%-12s %-30s %s" % (n, need, m.DESCRIPTION))
        return 0
    if args.action in ("install", "uninstall") and not args.components:
        sys.exit("Choose components to %s, or use all. Available: %s" % (args.action, ", ".join(ORDER)))

    ctx = Context(args)
    ctx.rollback_backend = BackendRollback(ctx)
    comps = resolve(args.components)
    if args.action == 'uninstall':
        names = {component.NAME for component in comps}
        pending = list(names)
        while pending:
            for dependent in UNINSTALL_DEPENDENTS.get(pending.pop(), ()):
                if dependent in REGISTRY and dependent not in names:
                    names.add(dependent)
                    pending.append(dependent)
                    comps.append(REGISTRY[dependent])
                    print('Including dependent component: ' + dependent)
        # Remove screen consumers first, then configuration before its helpers.
        removal_order = ('touchscreen', 'shaper', 'config', 'material', 'preload', 'moonraker')
        comps.sort(key=lambda component: removal_order.index(component.NAME))
    ctx.moonraker_implicit = 'moonraker' not in args.components
    if args.action == 'install':
        import preload_bundle
        unified=preload_bundle.bundle_relative(Path(__file__).resolve().parents[1]) == preload_bundle.CURRENT_BUNDLE
        if unified and any(c.NAME in ('config','material','preload') for c in comps):
            for name in ('config', 'material', 'preload'):
                if name in REGISTRY and not any(c.NAME == name for c in comps):
                    comps.append(REGISTRY[name])
                    print('Including required unified screen dependency: ' + name)
        if any(c.NAME == 'preload' for c in comps):
            # The screen bridge (/wmp-screen/: snapshot.jpg, api/tap, api/swipe) is
            # used for on-device checks, so a normal install keeps it current.
            for name in ('moonraker', 'touchscreen'):
                if name in REGISTRY and not any(c.NAME == name for c in comps):
                    comps.append(REGISTRY[name])
                    print('Including ' + name + ' with preload')
        comps.sort(key=lambda c: ORDER.index(c.NAME))
    ctx.installing_components = {component.NAME for component in comps} if args.action == 'install' else set()
    ctx.removing_components = {component.NAME for component in comps} if args.action == 'uninstall' else set()
    rc = 0
    try:
        try:
            # Moonraker recovery never touches Klipper and may run while Moonraker is down.
            if (args.action != "status" and not (args.action == "recover" and args.components == ["moonraker"])
                    and ctx.printing_now()):
                sys.exit("A print is in progress or paused. Finish or cancel it before changing the installation. "
                         + getattr(ctx, "print_admission_reason", "print_stats.state is printing or paused"))
        except DeployError as exc:
            print("!! Installation check: %s" % exc, file=sys.stderr)
            return 1
        if args.action == 'install' and not args.preflight_only:
            try:
                prepare_home(ctx)
            except Exception as error:
                print('!! Could not prepare ~/wmp for the printer user: ' + str(error), file=sys.stderr)
                return 1
        if args.action in ('install', 'uninstall') and not args.preflight_only:
            try:
                recover_interrupted(ctx)
            except Exception as error:
                print('!! An interrupted earlier operation could not be recovered; nothing was changed: '
                      + str(error), file=sys.stderr)
                return 1
        if args.action == 'recover':
            try:
                REGISTRY[args.components[0]].recover(ctx, args.journal)
            except Exception as error:
                print('!! Installation recovery unconfirmed: '+str(error), file=sys.stderr)
                return 1
            print('Recovery completed' + (' from ' + args.journal if args.journal else ''))
            cleanup_printer(ctx, [REGISTRY[args.components[0]]], 'install')
            return 0
        if args.action == 'install':
            failures = []
            for component in comps:
                print('=== %s: checking installation requirements' % component.NAME)
                try:
                    component.preflight(ctx)
                except Exception as exc:
                    failures.append(component.NAME)
                    print('!! %s: %s' % (component.NAME, exc), file=sys.stderr)
            if failures:
                print('Installation checks failed; no components installed. Fix the reported issue and retry.', file=sys.stderr)
                return 1
            print('All selected components passed installation checks.')
            if args.preflight_only:
                return 0
        if args.action=='uninstall':
            for component in comps:
                check=getattr(component,'preflight_uninstall',None)
                if check is not None:
                    try:
                        check(ctx)
                    except Exception as error:
                        print('Removal checks failed before any component was removed: '+str(error),file=sys.stderr)
                        return 1
            if args.preflight_only:
                print('Removal checks passed; no components removed or services restarted.')
                return 0
        need_restart = False
        for m in comps:
            print("=== %s: %s" % (m.NAME, args.action))
            try:
                if args.action in ("install","uninstall") and ctx.printing_now():
                    raise DeployError("A print started or paused after the checks. Finish or cancel it before retrying installation. "
                                      + getattr(ctx, "print_admission_reason", "print_stats.state is printing or paused"))
                receipt = getattr(m, args.action)(ctx)
                if args.action == 'install':
                    ctx.rollback_backend.record(m, receipt)
                else:
                    # This component is back to stock; drop its baseline and records.
                    cleanup_printer(ctx, [m], 'uninstall')
                if args.action != "status" and m.RESTART_AFTER == "klipper":
                    need_restart = True
                if args.action in ('install','uninstall') and getattr(m, 'RESTARTS_BACKEND', False):
                    need_restart = False
            except DeployError as e:
                print("!! %s: %s" % (m.NAME, e), file=sys.stderr)
                rc = 1
                if args.action == 'uninstall':
                    print('Removal stopped; later dependencies were retained.', file=sys.stderr)
                    return rc
                if args.action == 'install':
                    if recover_backend(ctx):
                        cleanup_printer(ctx, comps, 'install')
                    print('Installation stopped. Check component status before printing; non-backend changes may remain.', file=sys.stderr)
                    return rc
            except Exception as exc:
                if args.action=='uninstall':
                    print('!! '+m.NAME+': '+str(exc),file=sys.stderr)
                    print('Removal stopped with an unconfirmed outcome; later dependencies were retained.',file=sys.stderr)
                    return 1
                if args.action != 'install':
                    raise
                print('!! %s: %s' % (m.NAME, exc), file=sys.stderr)
                if recover_backend(ctx):
                    cleanup_printer(ctx, comps, 'install')
                print('Installation stopped. Check component status before printing; non-backend changes may remain.', file=sys.stderr)
                return 1
        if args.action=='uninstall' and getattr(ctx,'restored_config_services',None):
            try:
                REGISTRY['config'].activate_restored_services(ctx)
            except Exception as error:
                print('Restored service activation failed: '+str(error),file=sys.stderr)
                return 1
        if args.action=='uninstall' and getattr(ctx,'backend_restore_verified',False):
            try:
                REGISTRY['config'].wait_for_restored_backend(ctx)
            except Exception as error:
                print('Software restored; final backend connection is unconfirmed: '+str(error),file=sys.stderr)
                return 1
        if need_restart and not ctx.no_restart:
            if 'preload' in ctx.installing_components:
                try:
                    REGISTRY['preload'].verify_guard(ctx)
                except Exception as exc:
                    print('!! Final Klipper restart blocked: %s' % exc, file=sys.stderr)
                    return 1
            try:
                if ctx.printing_now():
                    raise DeployError('The printer became active. Files are uploaded, but Klipper was not restarted. Restart it after the print finishes.')
            except DeployError as exc:
                print('!! %s' % exc, file=sys.stderr)
                return 1
            if not ctx.restart_klipper():
                rc = 1
                if ctx.rollback_backend.pending and recover_backend(ctx):
                    cleanup_printer(ctx, comps, 'install')
                    print('Retrying startup once with the restored backend files.')
                    if not ctx.restart_klipper():
                        print('Previous backend startup remains unconfirmed; inspect the printer before use.', file=sys.stderr)
            for m in comps:
                if m.RESTART_AFTER == "klipper":
                    print("=== %s: status" % m.NAME)
                    m.status(ctx)
        if args.action == 'install' and rc == 0:
            cleanup_printer(ctx, comps, 'install')
    finally:
        ctx.close()
    return rc


if __name__ == "__main__":
    sys.exit(main())
