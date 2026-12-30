"""The game's files as the game resolves them, for model paths: loose files by MO2 priority, then the BSA archives, later wins.  Read only.

Archive layout (BSA v104 = LE, zlib; v105 = SE, LZ4 frame): UESP wiki "Skyrim Mod:Archive File Format".
Order (same page, and the ini's [Archive] lists): the archives named in sResourceArchiveList then sResourceArchiveList2, then for every
active plugin in load order "<stem>.bsa" and "<stem> - Textures.bsa"; a later archive beats an earlier one; a loose file beats every
archive.  An archive file present in several mods is the one of the highest priority mod (MO2 presents one Data folder).

    src = Source.for_set('Tuxborn'); data = src.open_model(r'Architecture\\WhiteRun\\x.nif')   # bytes, or None
"""
import os, re, struct, zlib
import lists

DIR_NAMES, FILE_NAMES, COMPRESSED, EMBEDDED = 0x1, 0x2, 0x4, 0x100    # archive flags
SIZE_TOGGLE, SIZE_MASK = 0x40000000, 0x3FFFFFFF                       # file record size word


class BsaError(Exception):
    pass


def norm(path):
    """A record's MODL (or an archive path) -> the key: lower case, backslashes, under meshes."""
    p = re.sub(r'\\+', r'\\', path.replace('/', '\\')).lstrip('\\').lower()
    if p.startswith('data\\'): p = p[5:]
    return p if p.startswith('meshes\\') else 'meshes\\' + p


class Archive:
    """One BSA.  files: key -> (offset, size, compressed)."""

    def __init__(self, path, suffix='.nif'):
        self.path = path; self.files = {}
        with open(path, 'rb') as f:
            head = f.read(36)
            if len(head) < 36 or head[:4] != b'BSA\0': raise BsaError('not a BSA: ' + path)
            ver, off, flags, ndir, nfile, _ndl, nfl = struct.unpack_from('<7I', head, 4)
            if ver not in (104, 105): raise BsaError('BSA version %d: %s' % (ver, path))
            if flags & (DIR_NAMES | FILE_NAMES) != DIR_NAMES | FILE_NAMES: raise BsaError('BSA without names: ' + path)
            self.version, self.flags = ver, flags
            f.seek(off)
            rsz = 16 if ver == 104 else 24
            table = f.read(ndir * rsz)
            counts = [struct.unpack_from('<I', table, i * rsz + 8)[0] for i in range(ndir)]
            recs = []
            for n in counts:
                ln = f.read(1)[0]; d = f.read(ln).rstrip(b'\0').decode('latin-1').lower()
                block = f.read(n * 16)
                recs += [(d, struct.unpack_from('<II', block, i * 16 + 8)) for i in range(n)]
            names = f.read(nfl).split(b'\0')
            if len(recs) != nfile or len(names) < nfile: raise BsaError('BSA file count does not match: ' + path)
            for (d, (size, offset)), nm in zip(recs, names):
                key = d + '\\' + nm.decode('latin-1').lower()
                if suffix and not key.endswith(suffix): continue
                packed = bool(size & SIZE_TOGGLE) != bool(flags & COMPRESSED)
                self.files[key] = (offset, size & SIZE_MASK, packed)

    def read(self, key):
        offset, size, packed = self.files[key]
        with open(self.path, 'rb') as f:               # no handle kept: a list has hundreds of archives
            f.seek(offset); data = f.read(size)
        if len(data) != size: raise BsaError('short read of %s in %s' % (key, self.path))
        if self.flags & EMBEDDED: data = data[1 + data[0]:]          # bstring: the file's own path before its data
        if not packed: return data
        want = struct.unpack_from('<I', data, 0)[0]
        if self.version == 105:
            import lz4.frame
            out = lz4.frame.decompress(data[4:])
        else:
            out = zlib.decompress(data[4:])
        if len(out) != want: raise BsaError('%s in %s: %d bytes, the archive says %d' % (key, self.path, len(out), want))
        return out


def _lines(path):
    with open(path, encoding='utf-8', errors='replace') as f: return f.read().splitlines()


def ini_archives(inis):
    """The [Archive] resource lists of the ini files; a later file overrides a key of an earlier one."""
    val = {}
    for p in inis:
        if not os.path.isfile(p): continue
        for line in _lines(p):
            m = re.match(r'\s*(sResourceArchiveList2?)\s*=\s*(.*)$', line, re.I)
            if m: val[m.group(1).lower()] = m.group(2)
    return [n.strip() for k in ('sresourcearchivelist', 'sresourcearchivelist2') for n in val.get(k, '').split(',') if n.strip()]


class Source:
    """dirs: Data-like folders, highest priority first.  plugins: active plugin file names in load order."""

    def __init__(self, dirs, plugins, ini_names=(), suffix='.nif'):
        self.loose = {}            # key -> real path
        bsas = {}                  # lower file name -> real path (first = highest priority)
        unlisted = []              # folders that could not be listed: reported in errors
        for d in dirs:
            try: entries = list(os.scandir(d))
            except OSError as e:
                if not (isinstance(e, FileNotFoundError) and os.path.basename(d) == 'overwrite'):   # MO2 makes overwrite on demand
                    unlisted.append((d, str(e)))
                continue
            for e in entries:
                low = e.name.lower()
                if low == 'meshes' and e.is_dir():
                    for root, _sub, files in os.walk(e.path):
                        rel = 'meshes' + root[len(e.path):].replace('/', '\\').lower()
                        for nm in files:
                            if nm.lower().endswith(suffix): self.loose.setdefault(rel + '\\' + nm.lower(), os.path.join(root, nm))
                elif low.endswith('.bsa'):
                    bsas.setdefault(low, e.path)
        order = [n.lower() for n in ini_names]
        for p in plugins:
            stem = os.path.splitext(p)[0].lower()
            order += [stem + '.bsa', stem + ' - textures.bsa']
        self.archives = []; self.index = {}; self.errors = unlisted; seen = set()
        for nm in order:
            if nm in seen or nm not in bsas: continue
            seen.add(nm)
            try: a = Archive(bsas[nm], suffix)
            except (BsaError, OSError, struct.error, IndexError) as e:
                self.errors.append((bsas[nm], str(e))); continue
            self.archives.append(a)
            for k in a.files: self.index[k] = a
        self.unloaded = sorted(set(bsas) - seen)      # archives no rule loads

    @classmethod
    def for_set(cls, name):
        """A set of lists.SETS: same plugin order as the scan, the MO2 folders in the profile's priority."""
        root, profile = lists.SETS[name]
        return cls.for_list(os.path.join(lists.MODLISTS, root), profile)

    @classmethod
    def for_list(cls, listroot, profile):
        order, _where, info = lists.resolve(listroot, profile, base_only=not profile)
        dirs = []
        if profile:
            prof = os.path.join(listroot, 'profiles', profile)
            mods = [l[1:].rstrip('\r') for l in _lines(os.path.join(prof, 'modlist.txt')) if l.startswith('+')]
            dirs = [os.path.join(listroot, 'overwrite')] + [os.path.join(listroot, 'mods', m) for m in mods]   # as lists.resolve
            inis = [os.path.join(prof, 'skyrim.ini'), os.path.join(prof, 'skyrimcustom.ini')]
        else:
            inis = [os.path.join(info['gamePath'], 'Skyrim_Default.ini')]
        names = ini_archives(inis)
        src = cls(dirs + [info['data']], order, names)
        if not names: src.errors.append((', '.join(inis), 'no [Archive] resource list: the base archives are not loaded'))
        return src

    def where(self, path):
        """-> the loose file or archive path that wins, or None"""
        k = norm(path)
        if k in self.loose: return self.loose[k]
        a = self.index.get(k)
        return a.path if a else None

    def open_model(self, path):
        """The bytes of the model the game would load for this MODL path, or None when no file or archive has it."""
        k = norm(path)
        p = self.loose.get(k)
        if p is not None:
            with open(p, 'rb') as f: return f.read()
        a = self.index.get(k)
        return a.read(k) if a else None
