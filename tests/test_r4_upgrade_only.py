"""Only upgrades from R4 are supported: pre-R4 adoption paths are gone."""
import inspect

import pytest
from test_deploy import deploy  # noqa: F401  Makes the deployment tools importable.


def test_preload_has_no_pre_inventory_adoption():
    import preload_bundle as pb
    from components import preload
    assert not hasattr(pb, 'adopt_legacy_preload') and not hasattr(pb, 'legacy_preload_resources')
    source = inspect.getsource(preload.uninstall) + inspect.getsource(preload.preflight_uninstall)
    assert 'legacy' not in source


def test_preload_uninstall_without_inventory_but_wmp_files_still_refuses(tmp_path):
    import preload_bundle as pb
    lib = tmp_path / 'lib'
    lib.mkdir()
    (lib / 'libwmp_old.so').write_bytes(b'x')
    with pytest.raises(ValueError, match='older than R4'):
        pb.restore_preload_factory(lib, tmp_path / 'override.conf')


def test_material_release_needs_the_ownership_inventory():
    from components import material
    assert 'Older installations have no inventory' not in inspect.getsource(material.release_helpers)


def test_touchscreen_has_no_pre_baseline_adoption():
    import touchscreen_runtime as runtime
    assert not hasattr(runtime, 'adopt_legacy_factory') and not hasattr(runtime, 'legacy_stamp_refresh')
    assert 'migration' not in inspect.signature(runtime.factory_candidate).parameters


def test_reconcile_has_no_pre_r4_migrations():
    import reconcile_screen_config as reconcile
    source = inspect.getsource(reconcile)
    for retired in ('variable_bed_drop\'', 'variable_return_speed', 'Older releases kept a hashed publication'):
        assert retired not in source, retired
    assert 'bed_mesh wmp_print' in source  # R4 saves this profile; R5 still drops it


def test_cleanup_no_longer_waits_for_old_format_screen_config():
    import printer_cleanup
    assert 'SCREEN_OWNERSHIP' not in inspect.getsource(printer_cleanup._config_backups)
