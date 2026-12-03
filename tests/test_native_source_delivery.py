"""Legacy C delivery remains available when no native package matches."""
import json, shutil, subprocess, sys
from pathlib import Path
import pytest
from test_deploy import deploy  # Establish the installer tool import path.
import preload_bundle as pb
from components import preload
from test_preload_bundle import vendor_client, bundle_copy, local_installer
ROOT=Path(__file__).resolve().parents[1]


def test_older_c_profile_does_not_require_native_source_archive(tmp_path,monkeypatch):
    root,home,drop,selected,commands,restarts,ctx=local_installer(tmp_path,monkeypatch,exact=False)
    (root/pb.BUNDLE/'source.tar.gz').unlink()
    shutil.rmtree(root/pb.BUNDLE/'source')
    preload.install(ctx)
    assert restarts and any(c.startswith('gcc ') and 'wmp_openace_compat.c' in c for c in commands)
    client=vendor_client('1.1.12')
    script=pb.preflight_script(root,str(client))
    result=subprocess.run([sys.executable,'-'],input=script,text=True,capture_output=True)
    assert result.returncode==0,result.stderr
    assert 'existing C fixes retained' in result.stdout


def test_no_native_bundle_retains_legacy_c_delivery_without_source_requirements(tmp_path,monkeypatch):
    root,home,drop,selected,commands,restarts,ctx=local_installer(tmp_path,monkeypatch,exact=False)
    shutil.rmtree(root/pb.BUNDLE)
    assert pb.load_bundle(root) is None
    assert pb.preflight_script(root,'unused')==''
    preload.install(ctx)
    assert restarts and any(c.startswith('gcc ') and 'wmp_openace_compat.c' in c for c in commands)
