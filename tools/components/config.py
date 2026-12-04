"""Component: Klipper config and required extras. Install and uninstall use SSH;
status uses Moonraker. Helpers are published before the config that needs them.
"""
import os
import json
import subprocess
import sys
import uuid

NAME = "config"
DESCRIPTION = "Printer configuration and required recovery/light helpers"
NEEDS_SSH = True
NEEDS_SUDO = False
RESTART_AFTER = "klipper"  # activate only after every selected component is installed

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SYNC = os.path.join(ROOT, "utils", "config_sync.py")


def _sync(args, env_extra=None):
    sys.stdout.flush()
    env = dict(os.environ)
    env.update(env_extra or {})
    return subprocess.call([sys.executable, SYNC] + args, env=env)


def preflight(ctx):
    import preflight as checks
    checks.config(ctx)


def install(ctx):
    if not hasattr(ctx, 'screen_config_plan'):
        raise ctx.DeployError('Configuration installation requires its SSH merge preflight.')
    import preflight as checks
    import reconcile_screen_config
    from . import material
    # Every helper referenced by the generated config must exist first,
    # including when config is installed without the material component.
    helpers = material.install(ctx, include_recovery=True, install_config=False, owner='config')
    directory = '/home/' + ctx.user + '/printer_data/config'
    backup = directory + '/.wmp-config-backup-' + uuid.uuid4().hex
    try:
        result = json.loads(checks.remote(ctx, reconcile_screen_config.remote_script(
            ROOT, directory, ctx.screen_config_plan, backup=backup), quiet=True))
    except Exception as error:
        raise ctx.DeployError('Configuration publication outcome is unknown; retained matching helpers. '
                              'Run the install again before restarting Klipper; it first restores an '
                              'unfinished publication (' + backup + '): ' + str(error)) from error
    if result.get('state') != 'published':
        if result.get('rollback_confirmed') is True:
            material.rollback(ctx, helpers)
        raise ctx.DeployError('Configuration publication failed: ' + result.get('error', 'unconfirmed result'))
    print('Published merged configuration; backup: ' + str(result.get('backup')))
    import kept_copy
    for copy in result.get('kept') or []:
        print(kept_copy.message(reconcile_screen_config.FILENAME, copy))
    return {'kind': 'preserved-screen-config',
            'plan': json.loads(json.dumps(ctx.screen_config_plan)),
            'backup': result.get('backup'), 'helpers': helpers}


def rollback(ctx, receipt):
    """Restore config before removing helpers it may reference; no restart."""
    if not isinstance(receipt, dict) or receipt.get('kind') != 'preserved-screen-config':
        raise ctx.DeployError('This configuration install has no automatic rollback receipt.')
    import preflight as checks
    import reconcile_screen_config
    from . import material
    try:
        result = json.loads(checks.remote(ctx, reconcile_screen_config.remote_script(
            ROOT, '/home/' + ctx.user + '/printer_data/config', receipt['plan'],
            action='restore', backup=receipt['backup']), quiet=True))
    except Exception as error:
        raise ctx.DeployError('Configuration restoration outcome is unknown; retained matching helpers: ' + str(error)) from error
    if result.get('state') != 'rolled-back':
        raise ctx.DeployError('Configuration restoration unconfirmed; retained matching helpers: ' + result.get('error', 'unknown result'))
    material.rollback(ctx, receipt['helpers'])


def interrupted(ctx):
    """Backup directories of configuration publications that never finished."""
    import preflight as checks
    if not ctx.user:
        ctx.ssh()
    code = ('''import json
from pathlib import Path
found = []
for backup in sorted(Path(%r).glob('.wmp-config-backup-*')):
    journal = backup / 'journal.json'
    if backup.is_symlink() or not backup.is_dir() or journal.is_symlink() or not journal.is_file():
        continue
    try:
        state = json.loads(journal.read_text(encoding='utf-8')).get('state')
    except (OSError, ValueError, AttributeError):
        continue
    if state in ('prepared', 'restoring', 'rollback-unconfirmed'):
        found.append(str(backup))
print(json.dumps(found))
''' % ('/home/' + ctx.user + '/printer_data/config'))
    return json.loads(checks.remote(ctx, code, quiet=True))


def recover(ctx, backup):
    """Restore printer config from an interrupted publication's backup directory."""
    import preflight as checks
    import reconcile_screen_config
    if not ctx.user:
        ctx.ssh()
    result = json.loads(checks.remote(ctx, reconcile_screen_config.remote_script(
        ROOT, '/home/' + ctx.user + '/printer_data/config', action='recover', backup=backup), quiet=True))
    if result.get('state') != 'rolled-back':
        if 'not interrupted' in result.get('error', ''):
            print('Configuration publication in ' + backup + ' had completed; nothing to restore. '
                  'Run the install again, or uninstall config to remove it.')
            return
        raise ctx.DeployError('Configuration restoration unconfirmed: ' + result.get('error', 'unknown result'))
    print('Configuration restored from ' + backup + '; restart Klipper before printing.')


def remove_configuration(ctx, material_only=False):
    """Plan against current files and disable only attributable package output."""
    import preflight as checks
    import reconcile_screen_config
    if not ctx.user:
        ctx.ssh()
    directory = '/home/' + ctx.user + '/printer_data/config'
    result = json.loads(checks.remote(ctx, reconcile_screen_config.remote_script(
        ROOT, directory, action='material-remove-plan' if material_only else 'remove-plan'), quiet=True))
    planned = result['plan']
    if planned['retained_dependencies']:
        raise ctx.DeployError('Uninstall incomplete; edited or unproven configuration still requires WM+ helpers: '
                              + ', '.join(planned['retained_dependencies']))
    for change in planned['changes']:
        print('Disable owned configuration in ' + change['file'] + '; preserve other settings')
    if planned['changes']:
        try:
            outcome = json.loads(checks.remote(ctx, reconcile_screen_config.remote_script(
                ROOT, directory, planned), quiet=True))
        except Exception as error:
            raise ctx.DeployError('Configuration removal outcome is unknown; helper modules retained: ' + str(error)) from error
        if outcome.get('state') != 'published':
            raise ctx.DeployError('Configuration removal unconfirmed; helper modules retained: '
                                  + outcome.get('error', 'unknown publication result'))
        print('Configuration removal backup: ' + str(outcome.get('backup')))
        services={'crowsnest.conf':'crowsnest','moonraker.conf':'moonraker'}
        ctx.restored_config_services=getattr(ctx,'restored_config_services',set()) | {
            services[change['file']] for change in planned['changes'] if change['file'] in services}
    dependencies = planned.get('retained_dependencies', [])
    if dependencies:
        print('Retained helper modules required by current configuration: ' + ', '.join(dependencies))
    if planned.get('retained_sections'):
        print('Preserved edited configuration sections: ' + ', '.join(planned['retained_sections']))
    return planned


def activate_restored_services(ctx):
    """Activate restored legacy daemon settings only after component removal."""
    from .touchscreen import run
    import time
    for name in sorted(getattr(ctx,'restored_config_services',set())):
        # Names come from the fixed map above, never a receipt or remote config.
        if name not in ('crowsnest','moonraker'):
            raise ctx.DeployError('Unexpected restored configuration service')
        _,error,rc=run(ctx.ssh(),'systemctl restart '+name+'.service',sudo=True,stream=False)
        if rc:
            raise ctx.DeployError('Restored '+name+' settings; restart unconfirmed: '+error)
        _,error,rc=run(ctx.ssh(),'systemctl is-active '+name+'.service',stream=False)
        if rc:
            raise ctx.DeployError('Restored '+name+' service is not active: '+error)
        if name=='moonraker':
            deadline=time.monotonic()+20
            while True:
                try:
                    if 'result' in json.loads(ctx.moonraker('/server/info')):
                        break
                except (OSError,ValueError):
                    pass
                if time.monotonic()>=deadline:
                    raise ctx.DeployError('Moonraker restart acknowledged but API recovery is unconfirmed')
                time.sleep(.25)
        print('Restored '+name+' configuration is active')


def wait_for_restored_backend(ctx):
    """A running Moonraker server may not yet have reconnected to Klipper."""
    import time
    deadline=time.monotonic()+30
    while True:
        try:
            result=json.loads(ctx.moonraker('/printer/info'))['result']
            if result.get('state')=='ready':
                print('Factory backend connection verified: Ready')
                return
            if result.get('state') in ('error','shutdown'):
                raise ctx.DeployError(result.get('state_message','Klipper is not ready'))
        except (OSError,ValueError,KeyError):
            pass
        if time.monotonic()>=deadline:
            raise ctx.DeployError('Moonraker did not reconnect to the restored Klipper within 30 seconds')
        time.sleep(.5)


def preflight_uninstall(ctx):
    """Refuse incomplete legacy removal before other components are removed."""
    import preflight as checks
    import reconcile_screen_config
    ctx.ssh()
    directory='/home/'+ctx.user+'/printer_data/config'
    planned=json.loads(checks.remote(ctx,reconcile_screen_config.remote_script(
        ROOT,directory,action='remove-plan'),quiet=True))['plan']
    if planned['retained_dependencies']:
        raise ctx.DeployError('Configuration removal has unresolved WM+ dependencies: '
                              + ', '.join(planned['retained_dependencies']))
    from .material import release_helpers
    release_helpers(ctx,'config',dry_run=True)


def uninstall(ctx):
    planned = remove_configuration(ctx)
    if planned['retained_dependencies']:
        raise ctx.DeployError('Uninstall incomplete: active configuration still requires WM+ helpers')
    from .material import release_helpers
    release_helpers(ctx, 'config')


def status(ctx):
    args = ["diff"] + (["--patch"] if ctx.diff else [])
    _sync(args, {"WMP_PRINTER": ctx.host})


def cleanup(ctx, action):
    """Remove this component's attempt state and WM+ leftovers ('install'), or its baseline ('uninstall')."""
    import printer_cleanup
    return printer_cleanup.run(ctx, NAME, action)
