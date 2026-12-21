"""Verify the manual Rail Bridge or Pair Link package and its access policy."""
from argparse import ArgumentParser
from hashlib import sha256
from pathlib import Path
import re
from struct import unpack_from, iter_unpack
from subprocess import check_output


ROOT = Path(__file__).absolute().parents[1]
TOOLS = ROOT / 'build' / 'opt' / 'devkitpro' / 'devkitA64' / 'bin'


def section(data, offset, size):
    assert offset + size <= len(data), 'Section out of range'
    return data[offset:offset + size]


def unpack_pfs0(package, build):
    magic, count, names_size, _ = unpack_from('<4sIII', package)
    assert magic == b'PFS0' and count == 2
    start = 16 + 24 * count
    names = section(package, start, names_size)
    output = {}
    end = 0
    for i in range(count):
        offset, size, name = unpack_from('<QQI', package, 16 + 24 * i)
        assert offset == end and size
        end += size
        filename = names[name:names.index(0, name)].decode('ascii')
        output[filename] = section(package, start + names_size + offset, size)
    assert set(output) == {'main', 'main.npdm'} and start + names_size + end == len(package)
    for name, content in output.items():
        assert content == (build / 'exefs' / name).read_bytes()
    assert output['main'][:4] == b'NSO0'
    return output['main.npdm']


def check_access(part, offset, linked):
    numbers = unpack_from('<6I', part, offset)
    fs, services, capabilities = [section(part, *numbers[i:i+2]) for i in (0, 2, 4)]
    assert unpack_from('<Q', fs, 4)[0] == 0, 'Filesystem permissions must stay disabled'
    assert services == b'\x06set:sys\x06hid:dbg', 'Unexpected service or hosted interface'
    calls = set()
    for (word,) in iter_unpack('<I', capabilities):
        if word & 31 == 15:
            base = (word >> 29) * 24
            calls.update(base + i for i in range(24) if word & (1 << (i + 5)))
    assert calls == linked, f'Encoded syscall mismatch {calls ^ linked}'


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--pair', action='store_true', help='verify the Pair Link helper')
    if parser.parse_args().pair:
        name, program_id, build_dir, package_dir = b'pair-link', 0x00FF5241494C5047, 'pair-helper', 'pair-manual'
    else:
        name, program_id, build_dir, package_dir = b'rail-bridge', 0x00FF5241494C4247, 'helper', 'manual'
    build = ROOT / 'build' / build_dir
    dest = ROOT / package_dir / 'atmosphere' / 'contents' / f'{program_id:016X}'
    path = dest / 'exefs.nsp'
    if not __debug__:
        raise RuntimeError('Run verification without Python optimization')
    assert set(dest.iterdir()) == {path}, 'Only exefs.nsp is permitted. No boot flag.'
    package = path.read_bytes()
    assert package == (build / 'exefs.nsp').read_bytes()
    meta = unpack_pfs0(package, build)
    assert meta[:4] == b'META' and meta[0x20:0x30].rstrip(b'\0') == name
    assert meta[14:16] == bytes([44, 3]) and unpack_from('<I', meta, 28)[0] == 0x8000
    a, size_a, b, size_b = unpack_from('<4I', meta, 0x70)
    aci = section(meta, a, size_a)
    acid = section(meta, b, size_b)
    assert aci[:4] == b'ACI0' and unpack_from('<Q', aci, 16)[0] == program_id
    assert acid[0x200:0x204] == b'ACID' and unpack_from('<QQ', acid, 0x210) == (program_id, program_id)
    elf = build / 'module.elf'
    assert elf.read_bytes()[:6] == b'\x7fELF\x02\x01' and elf.read_bytes()[18:20] == b'\xb7\0'
    asm = check_output([TOOLS / 'aarch64-none-elf-objdump.exe', '-d', elf], text=True)
    linked = {int(n, 16) for n in re.findall(r'\bsvc\s+#0x([0-9a-f]+)', asm)}
    assert {7, 11, 21, 22, 31, 33} <= linked <= {2, 3, 5, 6, 7, 11, 21, 22, 26, 27, 31, 33, 38, 40, 41, 81, 82}
    check_access(aci, 0x20, linked)
    check_access(acid, 0x220, linked)
    print('PASS: ARM64 helper, ExeFS, manual launch only, only set:sys and hid:dbg, no FS')
    print('Verified linked syscall IDs', sorted(linked))
    print('SHA256', sha256(package).hexdigest(), len(package), 'bytes')


if __name__ == '__main__':
    main()
