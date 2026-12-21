"""Small Windows Portable Devices client for a single Switch SD card.

Only immediate children of the repair folders and read-only Atmosphere report
folders can be accessed.
Importing the module does not open a device. File changes require an exact
case-sensitive name and SHA-256 of the current bytes in the same session.
"""
import ctypes as c
from contextlib import ExitStack
from hashlib import sha256
import re
from struct import unpack_from
from uuid import UUID


P, U, W, HR = c.c_void_p, c.c_uint32, c.c_wchar_p, c.c_int32
ref = c.byref
ole = c.WinDLL("ole32")
ole.CoInitializeEx.argtypes = [P, U]
ole.CoCreateInstance.argtypes = [P, P, U, P, P]
ole.CoTaskMemFree.argtypes = [P]
ole.CoTaskMemFree.restype = None
ole.CoUninitialize.restype = None


def _guid(s):
    return (c.c_ubyte * 16).from_buffer_copy(UUID(s).bytes_le)


class _Key(c.Structure):
    _fields_ = [('guid', c.c_ubyte * 16), ('pid', U)]


class _Variant(c.Structure):
    _fields_ = [('vt', c.c_uint16), ('reserved', c.c_uint16 * 3),
                ('string', P), ('padding', P)]


_OBJECT = 'EF6B490D-5CD8-437A-AFFC-DA8B60EE4A3C'
_CLIENT = '204D9F0C-2292-4080-9F42-40664E70F859'
_PARENT = _Key(_guid(_OBJECT), 3)
_NAME = _Key(_guid(_OBJECT), 4)
_FORMAT = _Key(_guid(_OBJECT), 6)
_TYPE = _Key(_guid(_OBJECT), 7)
_SIZE = _Key(_guid(_OBJECT), 11)
_ORIGINAL = _Key(_guid(_OBJECT), 12)
_GENERIC = _guid('0085E0A6-8D34-45D7-BC5C-447E59C73D48')
_UNSPECIFIED = _guid('30000000-AE6C-4804-98BA-C57B46965FE7')
_STORAGE = _Key(_guid('01A3057A-74D6-4E80-BEA7-DC4C212CE50A'), 7)
_RESOURCE = _Key(_guid('E81E79BE-34F0-41BF-B53F-F1A06AE87842'), 0)
_FOLDER = UUID('27E2E392-A111-48E0-AB0C-E17705A05F85').bytes_le
_MANAGER = ('0AF10CEC-2ECD-4B92-9581-34F6AE0637F3', 'A1567595-4C2F-4574-A6FA-ECEF917B9A40')
_DEVICE = ('F7C0039A-4762-488A-B4B3-760EF9A1BA9B', '625E2DF8-6392-4CF0-9AD1-3CFA5F17775C')
_VALUES = ('0C15D503-D017-47CE-9016-7B3F978721CC', '6848F6F2-3155-4F86-B6F5-263EEEAB3143')
_COLLECTION = ('08A99E2F-6D6D-4B80-AF5A-BAF2BCBE4CB9', '89B2E422-4F1B-4316-BCEF-A44AFEA83EB3')
_ALLOWED = {'switch', 'atmosphere/contents/00FF5241494C4247',
            'atmosphere/contents/00FF5241494C5047'}
_REPORTS = {'atmosphere/crash_reports', 'atmosphere/fatal_reports'}


def _check(hr, operation, exact=False):
    if hr < 0 or (exact and hr != 0):
        raise OSError(f'{operation} returned HRESULT 0x{hr & 0xffffffff:08X}')
    return hr


def _wstring(addr):
    if not addr:
        return ''
    try:
        return c.wstring_at(addr)
    finally:
        ole.CoTaskMemFree(addr)


class _Com:
    def __init__(self, ptr):
        if not ptr.value:
            raise OSError('WPD returned a null interface')
        self.ptr = ptr

    @classmethod
    def create(cls, pair):
        out = P()
        _check(ole.CoCreateInstance(ref(_guid(pair[0])), None, 1, ref(_guid(pair[1])), ref(out)),
               'CoCreateInstance')
        return cls(out)

    def call(self, slot, types=(), *args, exact=False):
        if not self.ptr:
            raise RuntimeError('Closed WPD interface')
        table = c.cast(self.ptr, c.POINTER(c.POINTER(P))).contents
        fn = c.WINFUNCTYPE(HR, P, *types)(table[slot])
        return _check(fn(self.ptr, *args), f'WPD method {slot}', exact)

    def child(self, slot, types=(), *args):
        out = P()
        self.call(slot, (*types, P), *args, ref(out))
        return _Com(out)

    def string(self, key):
        out = P()
        try:
            self.call(8, (P, P), ref(key), ref(out))
        except OSError:
            return ''
        return _wstring(out.value)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.call(2)
        self.ptr = None


def _switch_id():
    with _Com.create(_MANAGER) as manager:
        n = U()
        manager.call(3, (P, P), None, ref(n))
        if not 0 < n.value <= 1024:
            raise OSError('No portable devices or invalid device count')
        ids = (P * n.value)()
        manager.call(3, (P, P), ids, ref(n), exact=True)
        names = [_wstring(addr) for addr in ids if addr]
    devices = [x for x in names if re.search(r'VID_057E&PID_201D(?![0-9A-F])', x, re.I)]
    if len(devices) != 1:
        raise OSError(f'Expected one Switch MTP device, found {len(devices)}')
    return devices[0]


def _leaf(name):
    if not re.fullmatch(r'[a-zA-Z0-9_-][a-zA-Z0-9_.-]{0,254}', name) or name.endswith('.'):
        raise ValueError('Expected a single exact filename')
    return name


class SwitchSD:
    def __init__(self, readonly=False):
        self.readonly = readonly
        self.stack = None

    def __enter__(self):
        if self.stack is not None:
            raise RuntimeError('Switch session already open')
        with ExitStack() as stack:
            hr = ole.CoInitializeEx(None, 0)
            if hr != -2147417850:  # RPC_E_CHANGED_MODE means the caller already initialized STA.
                _check(hr, 'CoInitializeEx')
                stack.callback(ole.CoUninitialize)
            pnp = _switch_id()
            dev = stack.enter_context(_Com.create(_DEVICE))
            with _Com.create(_VALUES) as info:
                info.call(7, (P, W), ref(_Key(_guid(_CLIENT), 2)), 'Rail Bridge SD maintenance')
                info.call(9, (P, U), ref(_Key(_guid(_CLIENT), 9)),
                          0x80000000 if self.readonly else 0xc0000000)
                dev.call(3, (W, P), pnp, info.ptr, exact=True)
            stack.callback(dev.call, 8)
            self.content = stack.enter_context(dev.child(5))
            self.props = stack.enter_context(self.content.child(4))
            self.resources = stack.enter_context(self.content.child(5))
            cards = []
            for oid in self._ids('DEVICE'):
                with self.props.child(5, (W, P), oid, None) as values:
                    labels = (values.string(_NAME), values.string(_STORAGE))
                    if any(x.casefold() in ('sd card', 'microsd card') for x in labels):
                        cards.append(oid)
            if len(cards) != 1:
                raise OSError(f'Expected one Switch SD storage, found {len(cards)}')
            self.root = cards[0]
            self.stack = stack.pop_all()
        return self

    def __exit__(self, *_):
        stack, self.stack = self.stack, None
        stack.close()

    def _ids(self, parent):
        ids = []
        with self.content.child(3, (U, W, P), 0, parent, None) as enum:
            while True:
                oid, count = P(), U()
                hr = enum.call(3, (U, P, P), 1, ref(oid), ref(count))
                if count.value:
                    if not oid.value or count.value != 1:
                        raise OSError('Invalid WPD enumeration')
                    ids.append(_wstring(oid.value))
                if hr == 1 or not count.value:
                    break
        return ids

    def _entries(self, parent):
        result = []
        for oid in self._ids(parent):
            with self.props.child(5, (W, P), oid, None) as values:
                original = values.string(_ORIGINAL)
                name = original or values.string(_NAME)
                if not name:
                    # Haze may expose an unnamed item in the storage root.
                    # Never select any object without an exact filename.
                    if parent == self.root:
                        continue
                    raise OSError('WPD object without a filename')
                result.append((name, oid))
        return result

    def _lookup(self, parent, name, folder=False):
        matches = [(n, oid) for n, oid in self._entries(parent) if n.casefold() == name.casefold()]
        if not matches:
            raise FileNotFoundError(name)
        if len(matches) != 1 or matches[0][0] != name:
            raise ValueError(f'Ambiguous or non-exact name {name!r}')
        oid = matches[0][1]
        with self.props.child(5, (W, P), oid, None) as values:
            kind = (c.c_ubyte * 16)()
            values.call(28, (P, P), ref(_TYPE), ref(kind), exact=True)
            if (bytes(kind) == _FOLDER) != folder:
                raise ValueError(f'Unexpected object type for {name!r}')
            if not folder and values.string(_ORIGINAL) != name:
                raise ValueError('WPD did not confirm the exact original filename')
        return oid

    def _dir(self, path):
        if path not in _ALLOWED and not (self.readonly and path in _REPORTS):
            raise ValueError('Directory outside the allowed Switch maintenance paths')
        oid = self.root
        for part in path.split('/'):
            oid = self._lookup(oid, part, folder=True)
        return oid

    def _file(self, path):
        directory, _, name = path.rpartition('/')
        if directory in _REPORTS and not name.lower().endswith(('.log','.txt')):
            raise ValueError('Only text reports are supported')
        parent = self._dir(directory)
        return parent, self._lookup(parent, _leaf(name))

    def list(self, path):
        return [name for name, _ in self._entries(self._dir(path))]

    def _bytes(self, oid):
        optimum, count = U(), U()
        data, buf = bytearray(), c.create_string_buffer(65536)
        with self.resources.child(5, (W, P, U, P), oid, ref(_RESOURCE), 0, ref(optimum)) as stream:
            while True:
                count.value = 0
                hr = stream.call(3, (P, U, P), buf, len(buf), ref(count))
                if count.value > len(buf) or len(data) + count.value > 16 * 1024 * 1024:
                    raise OSError('Unexpected Switch file size')
                data.extend(buf.raw[:count.value])
                if hr == 1 or count.value == 0:
                    break
        return bytes(data)

    def read(self, path):
        return self._bytes(self._file(path)[1])

    def home_menu_info(self):
        """Read app labels only, plus presence of HOME overrides. No content writes."""
        if not self.readonly:
            raise PermissionError('Requires read-only session')
        for path in ('hbmenu.nro','switch/sphaira.nro','switch/sphaira/sphaira.nro'):
            try:
                obj = self.root
                for part in path.split('/'):
                    obj = self._lookup(obj,part,folder=not part.endswith('.nro'))
                data = self._bytes(obj)
                if data[16:20] != b'NRO0':
                    continue
                start, = unpack_from('<I',data,0x18)
                if start+56 > len(data) or data[start:start+4]!=b'ASET':
                    continue
                pos, length = unpack_from('<QQ',data,start+24)
                base = pos+start
                if length==0x4000 and base+length<=len(data):
                    title = data[base:base+0x200].split(b'\0',1)[0].decode('utf-8','replace')
                    ver = data[base+0x3060:base+0x3070].split(b'\0',1)[0].decode('utf-8','replace')
                    yield path, title, ver
            except FileNotFoundError:
                continue
            except (ValueError, OSError) as exc:
                yield path, str(exc)
        try:
            obj = self.root
            for part in ('atmosphere','contents','0100000000001000'):
                obj = self._lookup(obj,part,folder=True)
            yield 'HOME override folder', [x for x,_ in self._entries(obj) if x in ('romfs','exefs','flags')]
        except FileNotFoundError:
            yield 'HOME override folder', 'absent'

    def upload_verified(self, path, data, hex_sha256):
        """Create a new, versioned Pair Link staging file, then verify on-device bytes."""
        if self.readonly:
            raise PermissionError('Read-only Switch session')
        match = re.fullmatch(r'switch/PairLink([0-9]{3})\.new', path)
        if not match:
            raise ValueError('Only switch/PairLink###.new staging files are allowed')
        if not isinstance(data, bytes) or not 0x80 <= len(data) <= 16 * 1024 * 1024:
            raise ValueError('Expected bounded NRO file bytes')
        if sha256(data).hexdigest() != hex_sha256.lower():
            raise ValueError('Source SHA-256 mismatch')
        end, = unpack_from('<I', data, 0x18)
        if (data[16:20] != b'NRO0' or end < 0x80 or end + 56 > len(data)
                or data[end:end + 4] != b'ASET'):
            raise ValueError('Invalid NRO image')
        nacp, size = unpack_from('<QQ', data, end + 24)
        base = end + nacp
        version = '.'.join(match[1]).encode('ascii')
        if (nacp < 56 or size != 0x4000 or base + size > len(data)
                or data[base:base+10] != b'Pair Link\0'
                or data[base+0x3060:base+0x3070].split(b'\0', 1)[0] != version):
            raise ValueError('Wrong Pair Link title or version')
        return self._upload_new(path, data, hex_sha256)

    def stage_pair_helper(self, data, hex_sha256):
        """Create only the inactive .new file for the verified Pair Link 1.2.0 helper."""
        if self.readonly:
            raise PermissionError('Read-only Switch session')
        if (not isinstance(data, bytes) or len(data)>256*1024 or data[:4]!=b'PFS0'
                or b'pair-link\0' not in data or int(0x00FF5241494C5047).to_bytes(8,'little') not in data
                or sha256(data).hexdigest()!=hex_sha256.lower()):
            raise ValueError('Wrong Pair Link helper or digest')
        return self._upload_new('atmosphere/contents/00FF5241494C5047/PairLink120-helper.new',
                                data, hex_sha256)

    def _upload_new(self, path, data, hex_sha256):
        directory, _, name = path.rpartition('/')
        parent = self._dir(directory)
        buf = c.create_string_buffer(data)
        with _Com.create(_VALUES) as props:
            for key, text in ((_PARENT, parent), (_NAME, name), (_ORIGINAL, name)):
                props.call(7, (P, W), ref(key), text, exact=True)
            props.call(13, (P, c.c_uint64), ref(_SIZE), len(data), exact=True)
            props.call(27, (P, P), ref(_TYPE), ref(_GENERIC), exact=True)
            props.call(27, (P, P), ref(_FORMAT), ref(_UNSPECIFIED), exact=True)
            if any(n.casefold() == name.casefold() for n, _ in self._entries(parent)):
                raise FileExistsError(path)
            # CreateObjectWithPropertiesAndData, never GetStream in write mode.
            out, optimum = P(), U()
            self.content.call(7, (P, P, P, P), props.ptr, ref(out), ref(optimum), None, exact=True)
            with _Com(out) as stream:
                try:
                    chunk = min(optimum.value or 65536, 1024 * 1024)
                    offset = 0
                    while offset < len(data):
                        size = min(chunk, len(data) - offset)
                        written = U()
                        stream.call(4, (P, U, P), ref(buf, offset), size, ref(written), exact=True)
                        if written.value != size:
                            raise OSError('Incomplete WPD write')
                        offset += size
                    stream.call(8, (U,), 0, exact=True)
                except BaseException:
                    try:
                        stream.call(9)  # Revert this uncommitted creation.
                    except OSError:
                        pass
                    raise
        self._verify(path, hex_sha256)
        return True

    def _verify(self, path, digest):
        if self.readonly:
            raise PermissionError('Read-only Switch session')
        if not re.fullmatch('[0-9a-fA-F]{64}', digest):
            raise ValueError('An exact SHA-256 is required')
        parent, oid = self._file(path)
        if sha256(self._bytes(oid)).hexdigest() != digest.lower():
            raise ValueError(f'SHA-256 mismatch, leaving {path} untouched')
        return parent, oid

    def remove_verified(self, path, hex_sha256):
        parent, oid = self._verify(path, hex_sha256)
        buf = c.create_unicode_buffer(oid)
        item = _Variant(vt=31, string=c.cast(buf, P))
        with _Com.create(_COLLECTION) as ids:
            ids.call(5, (P,), ref(item), exact=True)
            self.content.call(8, (U, P, P), 0, ids.ptr, None, exact=True)
        name = path.rpartition('/')[2].casefold()
        if any(n.casefold() == name or i == oid for n, i in self._entries(parent)):
            raise OSError(f'Could not confirm removal of {path}')
        return True

    def rename_verified(self, path, hex_sha256, new_leaf):
        """Change only the original filename. Never issue a move, replace or copy."""
        new_leaf = _leaf(new_leaf)
        directory, _, old_leaf = path.rpartition('/')
        parent, oid = self._verify(path, hex_sha256)
        current = self._entries(parent)
        if any(n.casefold() == new_leaf.casefold() for n, _ in current):
            raise FileExistsError(new_leaf)
        if (old_leaf, oid) not in current:
            raise OSError('Source object changed before rename')
        with _Com.create(_VALUES) as values:
            values.call(7, (P, W), ref(_ORIGINAL), new_leaf, exact=True)
            result = P()
            hr = self.props.call(6, (W, P, P), oid, values.ptr, ref(result))
            if result.value:
                with _Com(result) as status:
                    if hr:
                        code = HR()
                        status.call(20, (P, P), ref(_ORIGINAL), ref(code))
                        _check(code.value, 'WPD filename change', exact=True)
            _check(hr, 'WPD filename change', exact=True)
        if any(n.casefold() == old_leaf.casefold() for n, _ in self._entries(parent)):
            raise OSError('Original name still present after WPD rename')
        self._verify(directory + '/' + new_leaf, hex_sha256)
        return True
