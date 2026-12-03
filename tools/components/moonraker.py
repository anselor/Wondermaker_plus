"""Reviewed Moonraker patches with separate backups and combined host recovery."""
import json
from pathlib import Path

import preload_bundle
import preflight as checks

NAME = 'moonraker'
DESCRIPTION = 'Keep status responsive and return reliable HTTP command errors'
NEEDS_SSH = True
NEEDS_SUDO = True
RESTART_AFTER = None
ROOT = Path(__file__).resolve().parents[1]
MODULES = ('moonraker_directory_patch', 'moonraker_http_error_patch', 'moonraker_subscription_patch', 'moonraker_directory_transaction',
           'moonraker_directory_service', 'moonraker_directory_install')


PATCHES = ('directory', 'http-error', 'subscriptions')

# Stock vendor 1.1.13 sources of the patched files. A printer that holds
# exactly our patch of these bytes but no receipt (the receipt was lost) is
# adopted on install and restored to them on uninstall.
STOCK_DIRECTORY = ROOT / 'moonraker_stock/1.1.13'
STOCK_FILES = {'directory': 'file_manager.py', 'http-error': 'application.py',
               'subscriptions': 'klippy_connection.py'}
STOCK_SHA256 = {
    'directory': 'a31117ad65e0f7833df573b3e566a7bb1650bd83e178fba70625e79e51688ace',
    'http-error': '3401b0654f655572a0e2aa755819b1590de8a0effa1b2681d10d970ec16f31cb',
    'subscriptions': '23f8fad5fc7a83b1787587624328cd534fb90a8dc5c29c56d501afd2206737f2',
}


def _stock(patch):
    import hashlib
    data = (STOCK_DIRECTORY / STOCK_FILES[patch]).read_bytes()
    if hashlib.sha256(data).hexdigest() != STOCK_SHA256[patch]:
        raise ValueError('Bundled stock Moonraker ' + STOCK_FILES[patch] + ' is altered; use an unmodified checkout')
    return data


# Printer-side: classify a source without a receipt, and adopt our orphaned patch.
ORPHAN = '''
import base64,os,tempfile
stock=base64.b64decode(%r)
def orphan_state():
    if (state/'receipt.json').exists() or not target.exists():
        return None
    current,_=tx.read_regular(target)
    if current==stock:
        return 'stock'
    try:
        if current==tx.reviewed_candidate(target,stock.decode()).encode():
            return 'patched'
    except (ValueError,SyntaxError,UnicodeError):
        pass
    return 'other'
def user_dirs():
    # ~/wmp and ~/wmp/backups belong to the printer user; this root-run step
    # writes only inside its own 0700 state directory below them.
    owner=home.stat()
    for directory in (home/'wmp',home/'wmp'/'backups'):
        if not directory.exists():
            directory.mkdir(mode=0o755)
            os.chown(directory,owner.st_uid,owner.st_gid)
def adopt():
    user_dirs()
    state.mkdir(mode=0o700,parents=True,exist_ok=True)
    fd,name=tempfile.mkstemp(prefix='.stock-',dir=str(state))
    try:
        with os.fdopen(fd,'wb') as stream:
            stream.write(stock)
        tx.prepare(target,state,original_backup=name)
    finally:
        os.unlink(name)
'''


def _paths(ctx, patch='directory'):
    if not ctx.user:
        ctx.ssh()
    home = '/home/' + ctx.user
    if patch not in PATCHES:
        raise ValueError('Unknown Moonraker patch')
    relative = {'directory': 'file_manager/file_manager.py', 'http-error': 'application.py',
                'subscriptions': 'klippy_connection.py'}[patch]
    return home, home + '/moonraker/moonraker/components/' + relative, home + '/wmp/backups/moonraker-' + patch + '-managed'


def _remote(ctx, body, *, sudo=False, patch='directory'):
    import base64
    body = ORPHAN % base64.b64encode(_stock(patch)).decode() + body
    # Execute reviewed local sources through stdin. Recovery never executes a
    # command or Python path supplied by an installer receipt.
    code = 'import sys,types\n'
    for name in MODULES:
        source = (ROOT / (name + '.py')).read_text(encoding='utf-8')
        code += ('m=types.ModuleType(%r);m.__file__=%r;sys.modules[%r]=m;'
                 'exec(compile(%r,m.__file__,"exec"),m.__dict__)\n') % (
                     name, str(ROOT / (name + '.py')), name, source)
    home, target, state = _paths(ctx, patch)
    code += ('from pathlib import Path\nimport json\n'
             'import moonraker_directory_transaction as tx\n'
             'import moonraker_directory_service as lifecycle\n'
             'from moonraker_directory_install import MoonrakerService\n'
             'target=Path(%r);state=Path(%r);home=Path(%r)\n') % (target, state, home)
    output = checks.remote(ctx, code + body, sudo=sudo, quiet=True)
    return json.loads(output)


def _enabled(ctx):
    if not getattr(ctx, 'moonraker_implicit', False):
        return True
    if preload_bundle.bundle_relative(ROOT.parent) != preload_bundle.CURRENT_BUNDLE:
        return False
    bundle = preload_bundle.load_bundle(ROOT.parent)
    code = ('import hashlib,json\nfrom pathlib import Path\n'
            'print(json.dumps(hashlib.sha256(Path(%r).read_bytes()).hexdigest()==%r))\n') % (
                _paths(ctx)[0] + '/TM_T1/bin/client', bundle['profile']['sha256'])
    return json.loads(checks.remote(ctx, code, quiet=True))


INSPECT = '''
unsupported=None
operation=lifecycle.read_operation(state)
if operation and operation['phase'] not in ('complete','recovered'):
    raise ValueError('An interrupted Moonraker operation was not recovered; run the install again')
if (state/'receipt.json').exists():
    _,original,installed=tx.load_record(target,state)
    current,_=tx.read_regular(target)
    if current not in tx.source_versions(target,state).values():
        try:
            tx.reviewed_candidate(target,current.decode('utf-8'))
        except (ValueError,SyntaxError,UnicodeError) as error:
            unsupported=str(error)
        before='original'
    else:
        before=tx.source_state(target,state,current)
elif target.name == 'klippy_connection.py' and not target.exists() and not state.exists():
    unsupported='subscription module absent'
elif orphan_state()=='patched':
    before='installed'  # our patch without its receipt; install adopts it
else:
    current,_=tx.read_regular(target)
    try:
        tx.reviewed_candidate(target,current.decode('utf-8'))
    except (ValueError,SyntaxError,UnicodeError) as error:
        unsupported=str(error)
    before='original'
if unsupported is not None:
    print(json.dumps({'unsupported':unsupported,'target':str(target)}))
else:
    MoonrakerService().inspect()
    print(json.dumps({'before':before,'created':not state.exists()}))
'''


def _inspect_patches(ctx):
    results = {}
    for patch in PATCHES:
        result = _remote(ctx, INSPECT, sudo=True, patch=patch)
        if patch == 'subscriptions' and 'unsupported' in result:
            print('Moonraker subscription cleanup skipped: ' + result['unsupported'])
            continue
        if 'unsupported' in result:
            print('Moonraker patches skipped: unsupported %s source %s: %s. '
                  'No Moonraker patch will be published; directory status stalls '
                  'and multiline HTTP error problems may remain.' %
                  (patch, result['target'], result['unsupported']))
            # Inspect the remaining patch too: a corrupt managed receipt or
            # unresolved service operation is not an unsupported-source skip.
        results[patch] = result
    return results


def preflight(ctx):
    ctx.moonraker_selected = _enabled(ctx)
    if not ctx.moonraker_selected:
        print('Moonraker patches not required for this legacy screen selection')
        return
    results = _inspect_patches(ctx)
    if any('unsupported' in result for result in results.values()):
        ctx.moonraker_selected = False
        return
    checks.require_paths(ctx, commands=('systemctl',),
                         files=(_paths(ctx)[0] + '/moonraker-env/bin/python',), sudo=True)


INSTALL = """
user_dirs()
if orphan_state()=='patched':
    adopt()
tx.prepare(target,state)
import subprocess
subprocess.run([str(home/'moonraker-env/bin/python'),'-c',
    'import pathlib,sys;compile(pathlib.Path(sys.argv[1]).read_bytes(),sys.argv[1],"exec")',
    str(tx.installed_path(state,tx.load_record(target,state)[0]))],check=True,timeout=15)
lifecycle.execute(target,state,MoonrakerService())
print(json.dumps({'source':tx.status(target,state)}))
"""


def install(ctx):
    selected = getattr(ctx, 'moonraker_selected', None)
    if selected is None:
        selected = _enabled(ctx)
    if not selected:
        return {'kind': 'moonraker-directory', 'skipped': True}
    results = _inspect_patches(ctx)
    if any('unsupported' in result for result in results.values()):
        return {'kind': 'moonraker-directory', 'skipped': True}
    entries = []
    for patch, result in results.items():
        entries.append({'patch': patch, 'state': _paths(ctx, patch)[2],
                        'before': result['before'], 'created': result.get('created', False)})
    receipt = {'kind': 'moonraker-patches', 'version': 1, 'patches': entries}
    try:
        for patch in results:
            _remote(ctx, INSTALL, sudo=True, patch=patch)
    except Exception:
        try:
            rollback(ctx, receipt)
        except Exception:
            backend = getattr(ctx, 'rollback_backend', None)
            if backend is not None:
                backend.blocked = True
            raise
        raise
    print('Verified Moonraker patches: ' + ', '.join(results))
    return receipt


def _receipt_entries(ctx, receipt):
    if receipt == {'kind': 'moonraker-directory', 'skipped': True}:
        return []
    if (isinstance(receipt, dict) and set(receipt) == {'kind', 'version', 'patches'}
            and type(receipt['version']) is int and receipt['version'] == 1
            and receipt['kind'] == 'moonraker-patches'):
        entries = receipt['patches']
    else:
        raise ctx.DeployError('Invalid Moonraker component recovery receipt')
    if not isinstance(entries, list) or not 1 <= len(entries) <= len(PATCHES):
        raise ctx.DeployError('Invalid Moonraker component recovery receipt')
    seen = set()
    for entry in entries:
        if (not isinstance(entry, dict) or set(entry) - {'created'} != {'patch', 'state', 'before'}
                or not isinstance(entry.get('created', False), bool)
                or entry['patch'] not in PATCHES or entry['patch'] in seen
                or entry['state'] != _paths(ctx, entry['patch'])[2]
                or entry['before'] not in ('original', 'installed', 'previous')
                or entry['before'] == 'previous' and entry['patch'] != 'directory'):
            raise ctx.DeployError('Invalid Moonraker component recovery receipt')
        seen.add(entry['patch'])
    return entries


def rollback(ctx, receipt):
    entries = _receipt_entries(ctx, receipt)
    # Recover any interrupted stop/publication before inspecting current HTTP
    # state for another patch. A live remote installer retains its file lock.
    for entry in entries:
        _remote(ctx, """
if not (state/'receipt.json').exists():
    if %r != 'original':raise ValueError('Missing Moonraker backup receipt')
    tx.reviewed_candidate(target,tx.read_regular(target)[0].decode())
else:
    _,original,installed=tx.load_record(target,state)
    current,_=tx.read_regular(target)
    if current not in tx.source_versions(target,state).values() and %r == 'original':
        # A fresh install may die before preparing its newly reviewed vendor
        # baseline. Rebaseline without restoring old source over that update.
        tx.prepare(target,state)
    lifecycle.execute(target,state,MoonrakerService(),recover=True)
print(json.dumps({'recovered':True}))
""" % (entry['before'], entry['before']), sudo=True, patch=entry['patch'])
    for entry in reversed(entries):
        _remote(ctx, """
service=MoonrakerService()
if (state/'receipt.json').exists():
    lifecycle.execute(target,state,service,restore=%r,previous=%r)
    result=tx.status(target,state)
else:
    tx.reviewed_candidate(target,tx.read_regular(target)[0].decode())
    service.verify(service.inspect())
    result='original'
print(json.dumps({'source':result}))
""" % (entry['before'] == 'original', entry['before'] == 'previous'), sudo=True, patch=entry['patch'])
        if entry.get('created') and entry['before'] == 'original':
            # This run created the receipt; with the original source back it
            # describes nothing, so remove it rather than leave "installed".
            _remote(ctx, """
import shutil
if (state/'receipt.json').exists():
    if tx.source_state(target,state)!='original':
        raise ValueError('Moonraker source is not the original after rollback')
    shutil.rmtree(state)
print(json.dumps({'removed':True}))
""", sudo=True, patch=entry['patch'])


def interrupted(ctx):
    """[None] when a Moonraker patch operation was left unfinished."""
    for patch in PATCHES:
        result = _remote(ctx, """
operation=lifecycle.read_operation(state) if state.exists() else None
print(json.dumps({'pending':bool(operation) and operation['phase'] not in ('complete','recovered')}))
""", sudo=True, patch=patch)
        if result['pending']:
            return [None]
    return []


def recover(ctx, _path=None):
    """Finish or undo an interrupted Moonraker patch operation from its printer-side state."""
    for patch in PATCHES:
        result = _remote(ctx, """
operation=lifecycle.read_operation(state) if state.exists() else None
pending=bool(operation) and operation['phase'] not in ('complete','recovered')
print(json.dumps({'recovered':bool(pending and lifecycle.execute(target,state,MoonrakerService(),recover=True))}))
""", sudo=True, patch=patch)
        if result['recovered']:
            print('Recovered interrupted Moonraker ' + patch + ' operation')


# Text only our patches add. A file without a receipt that carries one but is
# not exactly our patch of stock 1.1.13 was edited after patching: refuse.
# Other Moonraker sources without these marks are not ours and stay untouched.
UNMANAGED_REFUSAL = """
marks={'file_manager.py':'_wmp_directory_scan_lock','klippy_connection.py':'_closed_subscribers',
       'application.py':"self._reason}\\n        self.set_status(status_code)"}
if orphan_state()=='other':
    text=tx.read_regular(target)[0].decode('utf-8','replace').replace('\\r\\n','\\n')
    if marks[target.name] in text:
        raise ValueError(str(target)+' has the WM+ patch but was changed since; it is not the WM+ patch '
                         'of stock Moonraker 1.1.13. Restore it from the vendor firmware, then uninstall again')
"""


def preflight_uninstall(ctx):
    for patch in PATCHES:
        _remote(ctx,UNMANAGED_REFUSAL+"""
if (state/'receipt.json').exists():
    tx.load_record(target,state)
    if tx.source_state(target,state)=='changed':
        raise ValueError('Managed Moonraker source changed outside installer')
    operation=lifecycle.read_operation(state)
    if operation and operation['phase'] not in ('complete','recovered'):
        raise ValueError('An interrupted Moonraker operation was not recovered; run the uninstall again')
print(json.dumps({'state':'checked'}))
""",sudo=True,patch=patch)


def uninstall(ctx):
    entries = []
    for patch in PATCHES:
        managed = _remote(ctx, UNMANAGED_REFUSAL + """
if orphan_state()=='patched':
    adopt()  # our patch whose receipt was lost: restore the bundled stock
print(json.dumps((state/'receipt.json').exists()))
""", sudo=True, patch=patch)
        if managed:
            entries.append({'patch': patch, 'state': _paths(ctx, patch)[2], 'before': 'original'})
    if not entries:
        print('Moonraker sources are unmanaged; nothing to remove')
        return
    rollback(ctx, {'kind': 'moonraker-patches', 'version': 1, 'patches': entries})
    # The service lifecycle just restarted Moonraker with the restored config.
    getattr(ctx,'restored_config_services',set()).discard('moonraker')
    print('Original managed Moonraker implementations restored')


def status(ctx):
    for patch in PATCHES:
        result = _remote(ctx, """
print(json.dumps({'source':tx.status(target,state) if (state/'receipt.json').exists() else 'unmanaged'}))
""", sudo=True, patch=patch)
        print('Moonraker ' + patch + ' patch: ' + result['source'])


def cleanup(ctx, action):
    """Remove this component's attempt state and WM+ leftovers ('install'), or its baseline ('uninstall')."""
    import printer_cleanup
    return printer_cleanup.run(ctx, NAME, action)
