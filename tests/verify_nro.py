from pathlib import Path
from hashlib import sha256
from struct import unpack_from
import sys

root = Path(__file__).absolute().parents[1]
name, title, version = ('RailBridge', 'Rail Bridge', '1.0.0') if '--bridge' in sys.argv else ('RailTrace','Rail Trace','1.1.1')
if '--launcher' in sys.argv:
    name, title, version = 'HandheldLink', 'Handheld Link', '1.0.0'
if '--pair' in sys.argv:
    name, title, version = 'PairLink', 'Pair Link', '1.2.2'
image = (root / f'sd/switch/{name}.nro').read_bytes()
assert image[16:20] == b'NRO0'
assert (root / f'build/{name}.elf').read_bytes()[18:20] == b'\xb7\0'
end, = unpack_from('<I', image, 0x18)
assert image[end:end+4] == b'ASET'
prev = 0
for kind, offset in zip(['text','rodata','data'], [0x20,0x28,0x30]):
    start, length = unpack_from('<II', image, offset)
    assert start == prev and length != 0 and length % 4096 == 0
    prev = start+length
    print(kind, length)
assert prev == end
ico, nico, nacp, size = unpack_from('<QQQQ', image, end+8)
icon = image[end+ico:end+ico+nico]
if name == 'PairLink':
    from io import BytesIO
    from PIL import Image

    assert len(icon) == nico and icon == (root / 'assets/pair-link.jpg').read_bytes()
    standard = (root / 'build/opt/devkitpro/libnx/default_icon.jpg').read_bytes()
    # Match the tested launcher through SOF0, including JFIF, both quantization
    # tables and all three sampling factors. Huffman codes depend on the artwork.
    assert icon[:icon.index(b'\xff\xc4')] == standard[:standard.index(b'\xff\xc4')]
    assert icon.count(b'\xff\xc4') == 4 and icon.endswith(b'\xff\xd9')
    assert nico < 100 * 1024
    # SOF0 with 8-bit samples, 256 rows, 256 columns and three components.
    assert b'\xff\xc0\x00\x11\x08\x01\x00\x01\x00\x03' in icon
    with Image.open(BytesIO(icon)) as jpg:
        assert jpg.format == 'JPEG' and jpg.mode == 'RGB' and jpg.size == (256, 256)
        assert not jpg.info.get('progressive')
        assert jpg.info.get('jfif_version')==(1,1) and not jpg.info.get('comment')
        jpg.load()
    rgba = (root / 'assets/pair-link.rgba').read_bytes()
    ro, length = unpack_from('<II', image, 0x28)
    assert len(rgba) == 80 * 80 * 4 and rgba in image[ro:ro+length]
    assert image[end+nacp+0x3060:end+nacp+0x3070].split(b'\0', 1)[0] == version.encode()
    print('PASS: exact 256x256 baseline JPEG, 80x80 header RGBA and display version')
else:
    assert icon == (root / 'build/opt/devkitpro/libnx/default_icon.jpg').read_bytes()
assert size == 16384 and image[end+nacp:end+nacp+size] == (root / f'build/{name}.nacp').read_bytes()
assert image[end+nacp:].startswith(title.encode()+b'\0')
assert version.encode()+b'\0' in image[end+nacp:]
assert end+nacp+size == len(image)
print('PASS: ARM64 ELF, NRO segments, app name, icon and metadata')
print(len(image), 'bytes', sha256(image).hexdigest())
