"""Component: optional wm_material Klipper extra. Needs SSH (no sudo).
install atomically publishes material helpers and creates wm_material.cfg only
when absent. Existing configuration and filament data are preserved. Klipper
must restart afterwards (deploy.py does this).
"""
import os
import posixpath
import errno
import uuid
import json
import stat
import file_ownership
import kept_copy

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "klipper_extras")
EXTRA_DST = "klipper/klippy/extras/wm_material.py"      # relative to the printer user's home
CFG_DST = "printer_data/config/wm_material.cfg"

# Helpers earlier releases installed and recorded in the ownership inventory.
# printer_cleanup.RETIRED_HELPERS deletes the ones nothing imports any more.
RETIRED_HELPERS = {'wmp_openace_unit_removal_service.py', 'wmp_openace_feed_position.py',
                   'wmp_calibration_records.py'}

HELPERS = (
    'wmp_xy_homing.py',
    'wmp_raw_homing.py',
    'wmp_extruder_service.py',
    'wmp_printer_motion.py',
    'wmp_request_store.py',
    'wmp_openace_adapter.py',
    'wmp_openace_filament_service.py',
    'wmp_openace_tool_map_service.py',
    'wmp_openace_dryer_service.py',
    'wmp_openace_print_cancel.py',
    'wmp_orca_profiles.py',
    'wmp_orca_mapping.py',
    'wmp_nozzles.py',
    'wmp_nozzle_runtime.py',
    'wmp_saved_variables.py',
    'wmp_bed_mesh_discard.py',
    'wmp_recovery_retirement.py',
    'wmp_recovery_file_envelope.py',
    'wmp_plr_records.py',
    'wmp_filament_types.py',
    'wmp_filament_profiles.py',
    'wmp_persistence.py',
    'wmp_print_cancel.py',
    'wmp_stop_points.py',
    'wmp_resonance_stop.py',
    'wmp_component.py',
    'wmp_toolhead_service.py',
    'wmp_pickup_checks.py',
    'wmp_filament_recipes.py',
    'wmp_coupling_region.py',
    'wmp_plr_execution.py',
    'wmp_plr_motion.py',
    'wmp_plr_storage.py',
    'wmp_plr_worker.py',
    'wmp_plr_attempt.py',
    'wmp_plr_clearance.py',
    'wmp_plr_review.py',
    'wmp_plr_jobs.py',
    'wmp_print_submission.py',
    'wmp_print_preparation.py',
    'wmp_filament_accounting.py',
    'wmp_filament_planning.py',
    'wmp_filament_service.py',
    'wmp_toolchange_repair.py',
    'wmp_paused_service.py',
    'wmp_m600.py',
    'wmp_attention.py',
    'wmp_status_cost.py',
    'wmp_preload.py',
    'wmp_unload_hold.py',
    'wmp_observation.py',
    'wmp_material_settings.py',
    'wmp_filament_state.py',
    'wmp_config_save.py',
    'wmp_material_status.py',
    'wmp_screen_state.py',
    'wmp_screen_files.py',
    'wmp_screen_features.py',
    'wmp_command_routing.py',
    'wmp_material_owners.py',
    'wmp_probe_state.py',
    'wmp_probe_editor.py',
    'wmp_calibration_outcome.py',
    'wmp_calibration_progress.py',
    'wmp_nozzle_scrub.py',
    'wmp_nozzle_touch.py',
    'wmp_tool_probe.py',
    'wmp_offset_snapshot.py',
    'wmp_calibration_checkpoint.py',
    'wmp_bed_tramming.py',
    'wmp_calibration.py',
    'wmp_calibration_cleanup.py',
    'wmp_bed_level.py',
    'wmp_bed_level_measurements.py',
    'wm_material.py',
)





def exists(sftp, path):
    try:
        sftp.stat(path)
        return True
    except IOError:
        return False









NAME = "material"
DESCRIPTION = "Use touchscreen material settings for filament unloading"
NEEDS_SSH = True
NEEDS_SUDO = False
RESTART_AFTER = "klipper"


def _paths(ctx):
    home = "/home/%s" % ctx.user
    return home + "/" + EXTRA_DST, home + "/" + CFG_DST


def preflight(ctx):
    import preflight as checks
    checks.material(ctx)
    extra, _ = _paths(ctx)
    inventory_path = posixpath.join(posixpath.dirname(extra), file_ownership.FILENAME)
    _load_inventory(ctx.sftp(), inventory_path)


def _load_inventory(sftp, path):
    raw = _read(sftp, path)
    with open(os.path.join(ROOT, 'config/provenance/legacy-behavior.json'), encoding='utf-8') as stream:
        catalog = json.load(stream)['helpers']
    allowed = set(catalog) | set(HELPERS) | {'wmp_identification.py', 'wmp_recovery.py', 'wmp_case_light.py'}
    return raw, catalog, allowed, file_ownership.load(raw, allowed | RETIRED_HELPERS)


def _read(sftp, path):
    try:
        if hasattr(sftp,'lstat'):
            info=sftp.lstat(path)
            if not stat.S_ISREG(info.st_mode):
                raise ValueError('Refuse non-regular helper resource: '+path)
        with sftp.open(path, "rb") as stream:
            return stream.read()
    except IOError as error:
        if error.errno != errno.ENOENT:
            raise
        return None


def rollback(ctx, changes):
    """Restore only our published bytes; never overwrite a later operator edit."""
    sftp = ctx.sftp()
    def check(change):
        destination, _, backup, previous, content = change[:5]
        current = _read(sftp, destination)
        if current == previous:
            return False
        if current != content:
            raise RuntimeError('Concurrent edit at ' + destination)
        if previous is not None and backup is not None and _read(sftp, backup) != previous:
            raise RuntimeError('Backup mismatch at ' + backup)
        return True

    try:
        # Detect existing conflicts across the entire helper set before making
        # it a mixture of old and new versions. Recheck immediately before each
        # mutation as another writer may have changed a file since validation.
        for change in changes:
            check(change)
        for change in reversed(changes):
            destination, _, backup, previous, _ = change[:5]
            metadata=change[5] if len(change)>5 else None
            if not check(change):
                continue
            if previous is None:
                sftp.remove(destination)
            else:
                if backup is not None:
                    sftp.posix_rename(backup, destination)
                else:
                    # The protected installer receipt already contains the
                    # previous bytes; no per-update backup needs to litter the
                    # printer. The factory inventory is a different baseline.
                    temporary=destination+'.wmp-restore-'+uuid.uuid4().hex
                    with sftp.open(temporary,'wb') as stream:
                        stream.write(previous)
                    if _read(sftp,temporary)!=previous:
                        raise RuntimeError('Rollback upload readback mismatch')
                    try:
                        if metadata is not None:
                            sftp.chmod(temporary,metadata['mode'])
                            sftp.chown(temporary,metadata['uid'],metadata['gid'])
                        sftp.posix_rename(temporary,destination)
                    finally:
                        if _read(sftp,temporary)==previous:
                            sftp.remove(temporary)
            if _read(sftp, destination) != previous:
                raise RuntimeError('Rollback readback mismatch at ' + destination)
    except Exception as error:
        # Do not continue downgrading dependencies after an unconfirmed restore.
        raise RuntimeError('Helper rollback needs inspection: ' + str(error)) from error


def install(ctx, include_recovery=False, install_config=True, owner='material'):
    sftp = ctx.sftp()
    extra, cfg = _paths(ctx)
    token = uuid.uuid4().hex
    changes = []
    published = []
    temporary = []
    differing = []
    kept = []
    try:
        inventory_path = posixpath.join(posixpath.dirname(extra), file_ownership.FILENAME)
        inventory_before, catalog, _, inventory = _load_inventory(sftp, inventory_path)
        # Read every destination before publishing anything. Existing user
        # configuration is authoritative; defaults are only for first install.
        destinations = [(name, posixpath.join(posixpath.dirname(extra), name))
                        for name in HELPERS]
        if include_recovery:
            destinations.append(('wmp_identification.py', posixpath.join(posixpath.dirname(extra), 'wmp_identification.py')))
            destinations.append(('wmp_recovery.py', posixpath.join(posixpath.dirname(extra), 'wmp_recovery.py')))
            destinations.append(('wmp_case_light.py', posixpath.join(posixpath.dirname(extra), 'wmp_case_light.py')))
        if install_config and _read(sftp, cfg) is None:
            destinations.append(("wm_material.cfg", cfg))
        for name, destination in destinations:
            previous = _read(sftp, destination)
            metadata=None
            if previous is not None and hasattr(sftp,'stat'):
                info=sftp.stat(destination)
                metadata={'mode':info.st_mode & 0o777,'uid':info.st_uid,'gid':info.st_gid}
            with open(os.path.join(SRC, name), "rb") as stream:
                content = stream.read()
            if name.endswith('.py') and file_ownership.install(inventory, name, previous, content, owner, catalog, metadata):
                differing.append((name, destination, previous))
            if previous == content:
                continue
            staged = destination + ".wmp-upload-" + token
            temporary.append(staged)
            with sftp.open(staged, "wb") as stream:
                stream.write(content)
            if metadata is not None:
                sftp.chmod(staged,metadata['mode'])
                sftp.chown(staged,metadata['uid'],metadata['gid'])
            if _read(sftp, staged) != content:
                raise RuntimeError('Upload readback mismatch: ' + destination)
            backup = None
            changes.append((destination, staged, backup, previous, content, metadata))
        inventory_content = file_ownership.encode(inventory)
        if inventory_before != inventory_content:
            staged = inventory_path + '.wmp-upload-' + token
            temporary.append(staged)
            with sftp.open(staged, 'wb') as stream:
                stream.write(inventory_content)
            if hasattr(sftp,'chmod'):
                sftp.chmod(staged,0o600)
            if _read(sftp, staged) != inventory_content:
                raise RuntimeError('Helper inventory upload readback mismatch')
            backup = None
            # Immutable originals must be durable before the first helper write.
            info=sftp.stat(inventory_path) if inventory_before is not None and hasattr(sftp,'stat') else None
            metadata={'mode':info.st_mode & 0o777,'uid':info.st_uid,'gid':info.st_gid} if info else None
            changes.insert(0, (inventory_path, staged, backup, inventory_before, inventory_content, metadata))
        # A helper that is not what WM+ installed is kept next to it first;
        # a copy that cannot be saved stops here, before any publication.
        for name, destination, previous in differing:
            kept.append((name, kept_copy.keep_copy_sftp(sftp, destination, previous)))
        for change in changes:
            destination, staged, _, previous, content = change[:5]
            if _read(sftp, destination) != previous:
                raise RuntimeError('Destination changed during installation: ' + destination)
            # Record before rename: the server may commit and lose the reply.
            published.append(change)
            sftp.posix_rename(staged, destination)
            if _read(sftp, destination) != content:
                raise RuntimeError('Publication readback mismatch: ' + destination)
    except Exception:
        try:
            rollback(ctx, published)
        except Exception:
            backend = getattr(ctx, 'rollback_backend', None)
            if backend is not None:
                backend.blocked = True
            raise
        raise
    finally:
        for path in temporary:
            try:
                sftp.remove(path)
            except IOError as error:
                if error.errno != errno.ENOENT:
                    raise
    print("Installed material helpers; preserved existing configuration and filament data")
    for name, copy in kept:
        print(kept_copy.message(name, copy))
    return published


def uninstall(ctx):
    # Disable helper sections first. Retain helpers while legacy or user macros
    # still call them; deleting files first would strand the next Klipper boot.
    from . import config
    planned = config.remove_configuration(ctx, material_only=True)
    if planned['retained_dependencies']:
        raise ctx.DeployError('Material uninstall incomplete: remaining configuration requires its helpers; remove config first')
    release_helpers(ctx, 'material')
    # Keep the commented configuration and filament data for future reinstall.


def release_helpers(ctx, owner, dry_run=False):
    """Release a component's implicit and explicit helpers, retaining consumers.

    All conflicts are checked before the first restore. The inventory is updated
    last, so an interrupted removal can repeat original restorations safely.
    """
    sftp = ctx.sftp()
    extra, _ = _paths(ctx)
    directory = posixpath.dirname(extra)
    inventory_path = posixpath.join(directory, file_ownership.FILENAME)
    raw, _, _, inventory = _load_inventory(sftp, inventory_path)
    current = lambda name: _read(sftp, posixpath.join(directory, name))
    differing = []
    updated, changes = file_ownership.removal(inventory, owner, current, differing)
    if dry_run:
        # Check the final consumer's restore before any component is removed.
        # Checking each owner independently misses conflicts on shared files.
        for other in sorted(set(getattr(ctx, 'removing_components', ())) & file_ownership.OWNERS - {owner}):
            updated, additional = file_ownership.removal(updated, other, current)
            changes.update(additional)
        return updated, changes
    if not changes and raw == file_ownership.encode(updated):
        return
    # Validate all resources again immediately before each mutation.
    expected = {name: current(name) for name in changes}
    # A helper that is not what WM+ installed is kept beside it before any
    # restoration; a copy that cannot be saved stops the removal here.
    kept = [(name, kept_copy.keep_copy_sftp(sftp, posixpath.join(directory, name), expected[name]))
            for name in differing if name in changes and expected[name] is not None]
    for name, content in changes.items():
        path = posixpath.join(directory, name)
        if current(name) != expected[name]:
            raise ctx.DeployError('Concurrent helper edit before removal: ' + name)
        if content is None:
            sftp.remove(path)
        else:
            temporary = path + '.wmp-upload-' + uuid.uuid4().hex
            with sftp.open(temporary, 'wb') as stream:
                stream.write(content)
            metadata=updated['files'][name]['metadata']
            if metadata is not None:
                sftp.chmod(temporary,metadata['mode'])
                sftp.chown(temporary,metadata['uid'],metadata['gid'])
            sftp.posix_rename(temporary, path)
        if current(name) != content:
            raise ctx.DeployError('Helper removal readback mismatch: ' + name)
        print('Restored original helper state: ' + path)
    if _read(sftp, inventory_path) != raw:
        raise ctx.DeployError('Helper ownership changed during removal')
    if any(current(name) != content for name, content in changes.items()):
        raise ctx.DeployError('Helpers changed during removal')
    if raw is not None or inventory['files']:
        temporary = inventory_path + '.wmp-upload-' + uuid.uuid4().hex
        with sftp.open(temporary, 'wb') as stream:
            stream.write(file_ownership.encode(updated))
        if hasattr(sftp,'chmod'):
            sftp.chmod(temporary,0o600)
        sftp.posix_rename(temporary, inventory_path)
        if _read(sftp,inventory_path)!=file_ownership.encode(updated):
            raise ctx.DeployError('Helper ownership publication readback mismatch')
    for name, copy in kept:
        print(kept_copy.removal_message(name, copy))


def preflight_uninstall(ctx):
    ctx.ssh()
    release_helpers(ctx,'material',dry_run=True)


def status(ctx):
    sftp = ctx.sftp()
    extra, cfg = _paths(ctx)
    print("wm_material.py:  %s" % ("installed" if exists(sftp, extra) else "absent"))
    print("wm_material.cfg: %s" % ("installed" if exists(sftp, cfg) else "absent"))
    try:
        q = ctx.moonraker("/printer/objects/query?wm_material")
        print("Running helper:     %s" % ("present" if '"available"' in q else "not loaded; restart Klipper after installation"))
    except Exception as e:
        print("Running helper:     could not check Moonraker: %s" % e)


def cleanup(ctx, action):
    """Remove this component's attempt state and WM+ leftovers ('install'), or its baseline ('uninstall')."""
    import printer_cleanup
    return printer_cleanup.run(ctx, NAME, action)
