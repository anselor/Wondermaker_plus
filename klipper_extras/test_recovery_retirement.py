import os

from wmp_recovery_retirement import runtime_evidence_path


def test_runtime_copy_is_read_when_present(tmp_path):
    legacy, runtime = tmp_path / 'legacy.json', tmp_path / 'runtime.json'
    legacy.write_text('{}')
    assert runtime_evidence_path(str(legacy), str(runtime)) == str(legacy)
    runtime.write_text('{}')
    assert runtime_evidence_path(str(legacy), str(runtime)) == str(runtime)


def test_broken_runtime_link_is_not_replaced_by_the_older_copy(tmp_path):
    legacy, runtime = tmp_path / 'legacy.json', tmp_path / 'runtime.json'
    legacy.write_text('{}')
    os.symlink(tmp_path / 'missing', runtime)
    assert runtime_evidence_path(str(legacy), str(runtime)) == str(runtime)
