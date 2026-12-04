"""Factory screen resources remain distinct from immediately previous updates."""
import json
from pathlib import Path
import pytest
from conftest import fake_client, published_environment
from test_deploy import deploy
import preload_bundle as pb


def publish(root,version,drop=None):
    stage=root/('stage-'+version);stage.mkdir()
    source=stage/'screen.so';source.write_bytes(version.encode())
    (stage/'outputs.json').write_text(json.dumps({'libwmp_openace-compat.so':{'file':source.name,'sha256':pb.digest(source)}}))
    lib=root/'lib';drop=drop or root/'screen.conf'
    pb.publish_stage(stage,lib,drop,client=fake_client(root))
    return stage,lib,drop


def test_sealed_screen_preflight_detects_ownership_drift_without_writes(tmp_path):
    _, lib, drop = publish(tmp_path, 'r3')
    screen = lib / 'libwmp_openace-compat.so'
    inventory = pb._preload_inventory_path(lib)
    original_inventory = inventory.read_bytes()
    candidate = tmp_path / 'candidate.so'
    candidate.write_bytes(b'sealed candidate')
    digest = pb.digest(candidate)
    pb.check_screen_ownership(lib, drop, None, digest)

    # An edited library is replaced at publication (with a kept copy), so the
    # preflight neither refuses nor writes.
    screen.write_bytes(b'unknown local build')
    pb.check_screen_ownership(lib, drop, None, digest)
    assert inventory.read_bytes() == original_inventory
    assert screen.read_bytes() == b'unknown local build'

    screen.write_bytes(candidate.read_bytes())
    pb.check_screen_ownership(lib, drop, None, digest)
    assert inventory.read_bytes() == original_inventory


def test_update_then_factory_restore_does_not_restore_previous_wmp(tmp_path):
    _,lib,drop=publish(tmp_path,'r3')
    _,_,_=publish(tmp_path,'r4',drop)
    pb.restore_preload_factory(lib,drop)
    assert not drop.exists()
    assert not (lib/'libwmp_openace-compat.so').exists()
    assert pb.restore_preload_factory(lib,drop) is None


def test_update_rollback_restores_previous_generation_and_factory_evidence(tmp_path):
    _,lib,drop=publish(tmp_path,'r3')
    original=pb._preload_inventory_path(lib).read_bytes()
    second,_,_=publish(tmp_path,'r4',drop)
    pb.restore_publication(second)
    assert (lib/'libwmp_openace-compat.so').read_bytes()==b'r3'
    assert pb._preload_inventory_path(lib).read_bytes()==original
    pb.restore_preload_factory(lib,drop)
    assert not drop.exists()


def test_existing_custom_override_and_metadata_are_restored(tmp_path):
    drop=tmp_path/'screen.conf';drop.write_text('[Service]\nEnvironment="CUSTOM=1"\n');drop.chmod(0o640)
    before=drop.read_bytes()
    _,lib,_=publish(tmp_path,'r4',drop)
    pb.restore_preload_factory(lib,drop)
    assert drop.read_bytes()==before
    assert drop.stat().st_mode & 0o777 == 0o640


def test_edited_file_is_kept_beside_it_then_factory_restored(tmp_path):
    _,lib,drop=publish(tmp_path,'r4')
    drop.write_text('operator edit')
    kept=[]
    pb.restore_preload_factory(lib,drop,kept=kept)
    assert not drop.exists() and not (lib/'libwmp_openace-compat.so').exists()
    [[name,copy]]=kept
    assert name==drop.name and open(copy).read()=='operator edit'
