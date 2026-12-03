"""Installer paths kept only for older WM+ builds are gone."""
from types import SimpleNamespace as NS

import pytest
from test_deploy import deploy  # noqa: F401  Makes the deployment tools importable.


class DeployError(Exception):
    pass


def test_backend_rollback_has_no_untracked_config_path():
    import deploy as tool
    rollback = tool.BackendRollback(NS())
    assert not hasattr(rollback, 'untracked_config')


def test_config_rollback_refuses_the_retired_helpers_receipt():
    from components import config
    with pytest.raises(DeployError, match='no automatic rollback receipt'):
        config.rollback(NS(DeployError=DeployError), {'kind': 'config-helpers', 'helpers': []})


@pytest.mark.parametrize('receipt', [{'kind': 'moonraker-directory', 'state': 'installed', 'before': 'stock'}])
def test_moonraker_refuses_the_directory_only_receipts(receipt):
    from components import moonraker
    with pytest.raises(DeployError, match='Invalid Moonraker component recovery receipt'):
        moonraker._receipt_entries(NS(DeployError=DeployError), receipt)


def test_moonraker_transaction_and_install_entry_points_are_gone():
    import moonraker_directory_install
    import moonraker_directory_transaction
    assert not hasattr(moonraker_directory_transaction, 'transition')
    assert not hasattr(moonraker_directory_install, 'main')



def test_unconsumed_profile_import_protocol_is_not_published():
    from pathlib import Path
    source = (Path(__file__).resolve().parents[1] / 'klipper_extras/wmp_material_status.py').read_text()
    assert 'profile_import_protocol' not in source


def test_backend_owned_protocol_constants_are_gone():
    import json
    from pathlib import Path
    root = Path(__file__).resolve().parents[1]
    contract = json.loads((root / 'client-preload/unified-ui/native/backend_contract.json').read_text())
    assert 'backend_owned_protocols' not in contract
    retired = ('script_generation_protocol', 'print_cancel_ingress_protocol', 'command_generation_protocol')
    assert not set(retired) & set(contract['required']['wm_material'])
    status = (root / 'klipper_extras/wmp_material_status.py').read_text()
    assert not any(name in status for name in retired)


def test_preload_without_ownership_record_says_what_to_do(tmp_path):
    import pytest
    import preload_bundle as pb
    lib = tmp_path / 'lib'
    lib.mkdir()
    (lib / 'libwmp_old.so').write_bytes(b'x')
    with pytest.raises(ValueError, match='Uninstall the older WonderMaker\\+ build first'):
        pb.restore_preload_factory(lib, tmp_path / 'override.conf')


def test_material_status_has_no_duplicate_keys():
    import ast
    from pathlib import Path
    source = (Path(__file__).resolve().parents[1] / 'klipper_extras/wmp_material_status.py').read_text()
    for node in ast.walk(ast.parse(source)):
        if isinstance(node, ast.Dict):
            keys = [key.value for key in node.keys if isinstance(key, ast.Constant)]
            assert len(keys) == len(set(keys)), sorted(k for k in set(keys) if keys.count(k) > 1)
