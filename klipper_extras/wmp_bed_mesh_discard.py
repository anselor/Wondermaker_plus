# SPDX-License-Identifier: GPL-3.0-or-later
"""WMP_DISCARD_BED_MESH: drop an unsaved bed mesh profile without a restart.

BED_MESH_CALIBRATE keeps its result in memory and queues it for SAVE_CONFIG.
Discard puts the profile back to what printer.cfg holds on disk, removes only
that profile from the pending SAVE_CONFIG items and, when the discarded mesh is
active, activates the saved one (or turns compensation off if none was ever
saved). Nothing is written to disk.
"""
import collections
import sys

UNAVAILABLE = 'Discard is unavailable on this firmware.'
NOTHING = 'There is no unsaved bed mesh to discard.'
ALREADY_SAVED = 'This mesh is already saved.'
CONFIG_PARTS = ('autosave', 'status_save_pending', '_read_config_file',
                '_find_autosave_data', '_build_config_wrapper')


class BedMeshDiscard:
    def __init__(self, printer, busy_reason):
        """busy_reason() returns '' when idle, else why discard must wait."""
        self.printer = printer
        self.busy_reason = busy_reason

    def _parts(self):
        config = self.printer.lookup_object('configfile', None)
        bed_mesh = self.printer.lookup_object('bed_mesh', None)
        pmgr = getattr(bed_mesh, 'pmgr', None)
        module = sys.modules.get(type(pmgr).__module__) if pmgr is not None else None
        if (config is None or any(not hasattr(config, name) for name in CONFIG_PARTS)
                or module is None or not all(hasattr(module, name) for name in
                                             ('ZMesh', 'PROFILE_VERSION', 'PROFILE_OPTIONS'))
                or not all(callable(getattr(bed_mesh, name, None))
                           for name in ('get_mesh', 'set_mesh', 'update_status'))):
            return None
        return config, bed_mesh, pmgr, module

    @staticmethod
    def _pending(config, profile):
        return isinstance(config.status_save_pending.get('bed_mesh ' + profile), dict)

    def available(self, profile='default'):
        """Cheap status check: no disk reads."""
        try:
            parts = self._parts()
            return bool(parts and self._pending(parts[0], profile) and not self.busy_reason())
        except Exception:  # Status reads must never fail.
            return False

    @staticmethod
    def _parse(wrapper, section, module):
        """A profile exactly as ProfileManager reads it, or None if absent."""
        if not wrapper.fileconfig.has_section(section):
            return None
        config = wrapper.getsection(section)
        version = config.getint('version', 0)
        if version != module.PROFILE_VERSION:
            raise ValueError('profile version %d is not supported' % version)
        points = config.getlists('points', seps=(',', '\n'), parser=float)
        params = collections.OrderedDict()
        for key, kind in module.PROFILE_OPTIONS.items():
            params[key] = (config.getint(key) if kind is int else
                           config.getfloat(key) if kind is float else config.get(key))
        return {'points': points, 'mesh_params': params}

    def _saved(self, config, section, module):
        """(full saved profile, autosave-only section options) from printer.cfg."""
        path = self.printer.get_start_args()['config_file']
        data = config._read_config_file(path)
        regular, autosave = config._find_autosave_data(data)
        full = config._build_config_wrapper(regular + autosave, path)
        stored = config._build_config_wrapper(autosave, path).fileconfig
        options = None
        if stored.has_section(section):
            options = [(name, stored.get(section, name)) for name in stored.options(section)]
        return self._parse(full, section, module), options

    def cmd_WMP_DISCARD_BED_MESH(self, gcmd):
        profile = gcmd.get('PROFILE', 'default')
        parts = self._parts()
        if parts is not None and profile == 'default':
            # Maintenance Bed Leveling saves the same new mesh as default and as
            # bed_<C>: discarding it drops both pending profiles.
            for section in sorted(parts[0].status_save_pending):
                name = section[len('bed_mesh '):] if section.startswith('bed_mesh bed_') else ''
                if name[4:].isdigit() and self._pending(parts[0], 'default'):
                    self._discard(gcmd, name, quiet=True)
        self._discard(gcmd, profile)

    def _discard(self, gcmd, profile, quiet=False):
        parts = self._parts()
        if parts is None:
            raise gcmd.error(UNAVAILABLE)
        config, bed_mesh, pmgr, module = parts
        section = 'bed_mesh ' + profile
        if not self._pending(config, profile):
            if not quiet:
                gcmd.respond_info(NOTHING)
            return
        busy = self.busy_reason()
        if busy:
            raise gcmd.error(busy)
        try:
            saved, options = self._saved(config, section, module)
            current = self._parse(config.autosave, section, module)
            replacement = None
            active = bed_mesh.get_mesh()
            replace_active = active is not None and active.get_profile_name() == profile
            if saved is not None and replace_active:
                replacement = module.ZMesh(saved['mesh_params'], profile)
                replacement.build_mesh(saved['points'])
        except Exception as error:
            raise gcmd.error('The saved bed mesh could not be read: %s. The new mesh was kept.' % error)
        pending = dict(config.status_save_pending)
        del pending[section]
        if saved is not None and current == saved:
            # The pending values equal printer.cfg: only the queue entry goes.
            config.status_save_pending = pending
            config.save_config_pending = bool(pending)
            if not quiet:
                gcmd.respond_info(ALREADY_SAVED)
            return
        # Commit: autosave section, pending items, in-memory profile, active mesh.
        autosave = config.autosave.fileconfig
        if autosave.has_section(section):
            autosave.remove_section(section)
        if options is not None:
            autosave.add_section(section)
            for name, value in options:
                autosave.set(section, name, value)
        config.status_save_pending = pending
        config.save_config_pending = bool(pending)
        profiles = dict(pmgr.get_profiles())
        if saved is None:
            profiles.pop(profile, None)
        else:
            profiles[profile] = saved
        pmgr.profiles = profiles
        if replace_active:
            bed_mesh.set_mesh(replacement)
        bed_mesh.update_status()
        if saved is None:
            message = ('Discarded the new bed mesh; no mesh was saved, so bed mesh compensation is off.'
                       if replace_active else 'Discarded the new bed mesh; no mesh was saved.')
        elif replace_active:
            message = 'Discarded the new bed mesh; the saved mesh is active again.'
        else:
            message = 'Discarded the new bed mesh; the saved mesh is restored.'
        if not quiet:
            gcmd.respond_info(message)
