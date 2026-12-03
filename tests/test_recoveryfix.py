"""Exercise the actual preload record guard and emulate its ARM coordinate loads."""
from pathlib import Path
import shutil
import struct
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'client-preload/recovery-fix/wmp_recoveryfix.c'


@pytest.fixture(scope='module')
def harness(tmp_path_factory):
    tmp = tmp_path_factory.mktemp('recoveryfix')
    src = tmp / 'harness.c'
    src.write_text('#define WMP_RECOVERYFIX_TEST\n#include "' + str(SOURCE) + '"\n' + r'''
#include <assert.h>
static int starts, loads, write_new;
static int checkpoint_selections, accept_checkpoint;
static int reviews, accept_review = 1;
static int ready_state;
static int fake_ready(unsigned version) { assert(version == 1); return ready_state; }
static int fake_review(unsigned version, unsigned reason) {
    assert(version == 1 && reason == 1);
    reviews++; return accept_review;
}
static char selected_file[256] = "nested/part.gcode";
static int fake_selection(unsigned version, const char *file, const char *checkpoint,
                          const char *checkpoint_hash, const char *job_hash) {
    assert(version == 2 && file[0] && !checkpoint[0] && !checkpoint_hash[0] && !job_hash[0]);
    checkpoint_selections++;
    return accept_checkpoint;
}

static const char *fake_string(const void *p) { return p; }
static void fake_start(void) { starts++; }
static void fake_load(void *p) { (void)p; loads++; }
static void put(const char *path, const char *value) {
    FILE *f = fopen(path, "w"); assert(f); fputs(value, f); assert(!fclose(f));
}
static void fake_writer(void *name, double z, int pos, double e) {
    assert(z == 4.8 && pos == 185865 && e == 8.9);
    if (write_new) put(name, "[plr_data]\nlast_z=4.8\nlast_file_pos=185865\n");
}
int main(int argc, char **argv) {
    assert(argc == 3);
    if (!strcmp(argv[1], "identify")) {
        FILE *f = fopen(argv[2], "rb"); assert(f);
        const struct profile *ok = identify(f); fclose(f);
        if (ok) printf("%lx\n", (unsigned long)ok->selected_file);
        return ok ? 0 : 3;
    }
    if (!strcmp(argv[1], "words")) {
        for (size_t i = 0; i < 4; i++) {
            uint32_t words[3]; coordinate_words(words, coordinates[i].offset);
            assert(fwrite(words, sizeof words, 1, stdout) == 1);
        }
        return 0;
    }
    initialize(); /* Host executable must not match/patch. */
    assert(!chdir(argv[2]));
    char name[] = "plr_dataB.ini", marker[PATH_MAX]; uint64_t hash;
    assert(marker_path(name, marker, sizeof marker));
    string_data = fake_string; original_writer = fake_writer;
    original_loader = fake_load; original_start = fake_start;
    selected_file_string = selected_file; test_managed_selection = fake_selection;
    /* A job record left by an earlier build plays no part. */
    put("wmp_recovery_job.json", "{\"version\":1,\"state\":\"committed\",\"id\":\"job-a\"}");
    if (!strcmp(argv[1], "single-checkpoint")) {
        active_profile = &profiles[2];
        accept_checkpoint = 1;
        start_recovery();
        assert(checkpoint_selections == 1 && starts == 0);
        return 0;
    }
    if (!strcmp(argv[1], "stock-fallback")) {
        /* Without a ready WM+ screen every reviewed client continues from a
         * verified record through stock preparation. */
        test_managed_ready = fake_ready; ready_state = 0;
        put(name, "[plr_data]\nlast_z=4.8\nlast_file_pos=185865\n");
        assert(stamp_record(name)); load_checkpoint(name);
        for (int i = 0; i < 3; i++) {
            active_profile = &profiles[i]; start_recovery(); assert(starts == i + 1);
        }
        test_managed_selection = NULL;
        start_recovery(); assert(starts == 4);
        /* A ready WM+ screen owns Continue. */
        test_managed_selection = fake_selection; ready_state = 1; accept_checkpoint = 1;
        start_recovery(); assert(starts == 4 && checkpoint_selections == 1);
        return 0;
    }
    if (!strcmp(argv[1], "receiver-refuses")) {
        test_managed_review = fake_review;
        active_profile = &profiles[2];
        put(name, "[plr_data]\nlast_z=4.8\nlast_file_pos=185865\n");
        assert(stamp_record(name));
        struct stat marker_info; assert(!stat(marker, &marker_info));
        assert((marker_info.st_mode & 0777) == 0644);
        load_checkpoint(name);
        /* A present receiver that refuses never hands Continue to stock. */
        start_recovery(); assert(starts == 0 && checkpoint_selections == 1 && reviews == 1);
        accept_review = 0;
        start_recovery(); assert(starts == 0 && checkpoint_selections == 2 && reviews == 2);
        selected_file[0] = 0;
        start_recovery(); assert(starts == 0 && checkpoint_selections == 2 && reviews == 3);
        strcpy(selected_file, "nested/part.gcode");
        assert(verify_record(name, &hash)); /* the record is untouched */
        test_managed_selection = NULL; /* coordinate-fix-only installation */
        start_recovery(); assert(starts == 1);
        return 0;
    }
    if (!strcmp(argv[1], "legacy-marker")) {
        char body[160];
        put(name, "[plr_data]\nlast_z=4.8\nlast_file_pos=185865\n");
        assert(file_hash(name, &hash));
        /* Markers from builds that bound a job record still prove coordinates. */
        snprintf(body, sizeof body, LEGACY_MATERIAL_FORMAT " %016llx %016llx\n",
                 (unsigned long long)hash, 0x1234ULL);
        put(marker, body); assert(verify_record(name, &hash));
        test_managed_selection = NULL;
        load_checkpoint(name); start_recovery(); assert(starts == 1);
        snprintf(body, sizeof body, LEGACY_MATERIAL_FORMAT " %016llx\n", (unsigned long long)hash);
        put(marker, body); assert(!verify_record(name, &hash));
        snprintf(body, sizeof body, LEGACY_MATERIAL_FORMAT " %016llx zz\n", (unsigned long long)hash);
        put(marker, body); assert(!verify_record(name, &hash));
        snprintf(body, sizeof body, FORMAT " %016llx %016llx\n", (unsigned long long)hash, 1ULL);
        put(marker, body); assert(!verify_record(name, &hash));
        snprintf(body, sizeof body, LEGACY_MATERIAL_FORMAT " %016llx %016llx\n",
                 (unsigned long long)hash + 1, 0x1234ULL);
        put(marker, body); assert(!verify_record(name, &hash));
        /* A new write replaces the legacy marker with the current format. */
        write_new = 1; put(name, "[plr_data]\nlast_z=5.0\nlast_file_pos=190000\n");
        save_checkpoint(name, 4.8, 185865, 8.9); assert(verify_record(name, &hash));
        FILE *f = fopen(marker, "r"); assert(f); assert(fgets(body, sizeof body, f)); fclose(f);
        assert(!strncmp(body, FORMAT " ", strlen(FORMAT) + 1));
        return 0;
    }
    test_managed_selection = NULL; /* legacy coordinate-fix-only mode */
    put(name, "[plr_data]\nlast_z=4.29526\nlast_file_pos=185865\n");
    assert(!verify_record(name, &hash));
    load_checkpoint(name); start_recovery(); assert(starts == 0 && loads == 1);
    /* A no-op writer cannot bless untouched legacy coordinates. */
    save_checkpoint(name, 4.8, 185865, 8.9);
    assert(!verify_record(name, &hash));
    /* An actual corrected write is marked and can be selected/resumed. */
    write_new = 1; save_checkpoint(name, 4.8, 185865, 8.9);
    assert(verify_record(name, &hash));
    start_recovery(); assert(starts == 0); /* cached legacy data is invalid */
    load_checkpoint(name); start_recovery(); assert(starts == 1);
    /* Stock overwrite, changed position, or partial file invalidates marker. */
    put(name, "[plr_data]\nlast_z=4.29526\nlast_file_pos=185865\n");
    assert(!verify_record(name, &hash)); start_recovery(); assert(starts == 1);
    put(name, ""); assert(!verify_record(name, &hash));
    put(name, "[plr_data]\nlast_z=4.8\nlast_file_pos=185865\n");
    put(marker, "WMP-RAW-XYZ-1 0\n"); assert(!verify_record(name, &hash));
    assert(stamp_record(name)); assert(verify_record(name, &hash));
    load_checkpoint(name);
    /* Even a newly valid record requires reloading the cached client state. */
    put(name, "[plr_data]\nlast_z=5.0\nlast_file_pos=190000\n");
    assert(stamp_record(name)); start_recovery(); assert(starts == 1);
    load_checkpoint(name); start_recovery(); assert(starts == 2);
    char malformed[160];
    assert(file_hash(name, &hash));
    snprintf(malformed, sizeof malformed, FORMAT " %016llx garbage\n", (unsigned long long)hash);
    put(marker, malformed); assert(!verify_record(name, &hash));
    unlink(marker); start_recovery(); assert(starts == 2);
    return 0;
}
''')
    binary = tmp / 'harness'
    subprocess.run(['gcc', '-O2', '-Wall', '-Wextra', '-Werror', '-pthread', str(src), '-ldl', '-o', str(binary)], check=True)
    subprocess.run(['gcc', '-shared', '-fPIC', '-O2', '-Wall', '-Wextra', '-Werror', '-pthread', str(SOURCE), '-ldl', '-o', str(tmp / 'lib.so')], check=True)
    return binary


def test_checkpoint_format_and_cached_state_guard(harness, tmp_path):
    subprocess.run([str(harness), 'exercise', str(tmp_path)], check=True)


def test_markers_from_job_binding_builds_still_verify(harness, tmp_path):
    subprocess.run([str(harness), 'legacy-marker', str(tmp_path)], check=True)


@pytest.mark.parametrize('version,changed_address', [
    ('1.1.08', 0x62f650),
    ('1.1.12', 0x62f9b8),
    ('1.1.13', 0x62f9a4),
])
def test_only_reviewed_client_is_patched(harness, tmp_path, version, changed_address):
    elf = ROOT / f'analysis/fw_{version}_payload/root/home/t13dp/TM_T1/bin/client'
    assert subprocess.run([str(harness), 'identify', str(harness)]).returncode == 3
    if not elf.exists():
        pytest.skip('vendor ELF not present')
    subprocess.run([str(harness), 'identify', str(elf)], check=True)
    changed = tmp_path / 'client'
    shutil.copyfile(elf, changed)
    with changed.open('r+b') as f:
        f.seek(changed_address - 0x400000)
        original = f.read(1)
        f.seek(-1, 1)
        f.write(bytes([original[0] ^ 1]))
    assert subprocess.run([str(harness), 'identify', str(changed)]).returncode == 3


@pytest.mark.parametrize('writer', [0x62f4bc, 0x62f824, 0x62f810])
def test_arm_coordinate_loads_use_logical_xyz(harness, writer):
    unicorn = pytest.importorskip('unicorn')
    from unicorn.arm64_const import UC_ARM64_REG_D0, UC_ARM64_REG_X0
    words = subprocess.check_output([str(harness), 'words', '-'])
    emu = unicorn.Uc(unicorn.UC_ARCH_ARM64, unicorn.UC_MODE_ARM)
    emu.mem_map(0x62f000, 0x2000)
    emu.mem_map(0xe645000, 0x1000)
    # Same physical point, with nonzero tool offset plus bed compensation.
    emu.mem_write(0xe645460, struct.pack('<4d', 188.078125, 252.032813, 4.29526255, 123))
    logical = [188.0, 252.3, 4.8, 8.9]
    emu.mem_write(0xe645868, struct.pack('<4f', *logical))
    for index, (address, axis) in enumerate([(writer + 0x18c, 2), (writer + 0x1a4, 2), (writer + 0x20c, 0), (writer + 0x270, 1)]):
        emu.mem_write(address, words[index * 12:index * 12 + 12])
        emu.emu_start(address, address + 12)
        result = struct.unpack('<d', struct.pack('<Q', emu.reg_read(UC_ARM64_REG_D0)))[0]
        assert result == pytest.approx(logical[axis], abs=1e-5)
        assert emu.reg_read(UC_ARM64_REG_X0) == 0xe645000


@pytest.mark.parametrize('version,expected,precision', [
    ('1.1.08', {
        0x62f4bc: 'ff433dd1fd7b00a9fd030091f30b00f9',
        0x62c2a8: '0c0882d2ff632ccbfd7b00a9fd030091',
        0x62d5d8: 'ff033ad1fd7b00a9fd030091f30b00f9',
    }, [0x62f630, 0x62f6b0, 0x62f714]),
    ('1.1.12', {
        0x62f824: 'ff433dd1fd7b00a9fd030091f30b00f9',
        0x62c600: '0c0882d2ff632ccbfd7b00a9fd030091',
        0x62d930: 'ff033ad1fd7b00a9fd030091f30b00f9',
    }, [0x62f998, 0x62fa18, 0x62fa7c]),
    ('1.1.13', {
        0x62f810: 'ff433dd1fd7b00a9fd030091f30b00f9',
        0x62c5ec: '0c0882d2ff632ccbfd7b00a9fd030091',
        0x62d91c: 'ff033ad1fd7b00a9fd030091f30b00f9',
    }, [0x62f984, 0x62fa04, 0x62fa68]),
])
def test_reviewed_prologues_and_precision_sites(version, expected, precision):
    elf = ROOT / f'analysis/fw_{version}_payload/root/home/t13dp/TM_T1/bin/client'
    if not elf.exists():
        pytest.skip('vendor ELF not present')
    data = elf.read_bytes()
    # All relocated instructions are stack/register operations, never PC relative.
    for address, prologue in expected.items():
        assert data[address - 0x400000:address - 0x400000 + 16].hex() == prologue
    for address in precision:
        assert struct.unpack_from('<I', data, address - 0x400000)[0] == 0x52800020


def test_1113_recovery_coordinate_sources_still_need_conversion():
    elf = ROOT / 'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'
    if not elf.exists():
        pytest.skip('vendor ELF not present')
    data = elf.read_bytes()
    # ADRP/ADD still address compensated double[4] at 0xe645460, not
    # the logical float[4] vector at 0xe645868 used by coordinate_words.
    for offset, load in [(0x18c, '000840fd'), (0x1a4, '000840fd'),
                         (0x20c, '000040fd'), (0x270, '000440fd')]:
        address = 0x62f810 + offset - 0x400000
        assert data[address:address + 12].hex() == 'a00007d000801191' + load


def test_present_receiver_keeps_continue_even_when_it_refuses(harness, tmp_path):
    subprocess.run([str(harness), 'receiver-refuses', str(tmp_path)], check=True)


@pytest.mark.parametrize('version', ['1.1.08', '1.1.12', '1.1.13'])
def test_selected_filename_uses_verified_nonexported_stock_global(harness, version):
    elf = ROOT / f'analysis/fw_{version}_payload/root/home/t13dp/TM_T1/bin/client'
    if not elf.exists():
        pytest.skip('reviewed vendor ELF not present')
    symbol = '_Z14plr_gcode_pathB5cxx11'
    dynamic = subprocess.check_output(['readelf', '--dyn-syms', '-W', str(elf)], text=True)
    assert symbol not in dynamic  # dlsym cannot resolve this stock global.
    symbols = subprocess.check_output(['readelf', '-Ws', str(elf)], text=True)
    entry = next(line.split() for line in symbols.splitlines() if line.endswith(symbol))
    address = int(subprocess.check_output([str(harness), 'identify', str(elf)]), 16)
    assert address == int(entry[1], 16) and entry[2:4] == ['32', 'OBJECT']


def test_recovery_falls_back_to_stock_without_a_ready_receiver(harness, tmp_path):
    subprocess.run([str(harness), 'stock-fallback', str(tmp_path)], check=True)


def test_single_checkpoint_selection_does_not_require_native_checkpoint_files(harness, tmp_path):
    subprocess.run([str(harness), 'single-checkpoint', str(tmp_path)], check=True)
