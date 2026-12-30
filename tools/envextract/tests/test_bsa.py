"""bsa on synthetic archives and a synthetic list: both versions, compression, embedded names, override order."""
import os, sys, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [os.path.dirname(HERE), HERE]
import bsa
import nifsynth as S

try: import lz4.frame
except ImportError: lz4 = None

A, B, C = 'meshes\\arch\\a.nif', 'meshes\\arch\\b.nif', 'meshes\\rock\\c.nif'


def put(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f: f.write(data.encode() if isinstance(data, str) else data)


@unittest.skipIf(lz4 is None, 'lz4 not installed')
class Archives(unittest.TestCase):
    def test_versions_compression_and_names(self):
        files = {A: b'alpha' * 300, B: b'beta' * 200, C: b'gamma', 'textures\\x.dds': b'no'}
        with tempfile.TemporaryDirectory() as tmp:
            for version in (104, 105):
                for compress in (False, True):
                    for embed in (False, True):
                        for toggle in ((), (B,)):
                            p = os.path.join(tmp, 'x.bsa'); put(p, S.bsa(version, files, compress, embed, toggle))
                            a = bsa.Archive(p)
                            self.assertEqual(set(a.files), {A, B, C})
                            for k in a.files: self.assertEqual(a.read(k), files[k], (version, compress, embed, toggle, k))

    def test_paths(self):
        for p in ('Arch\\A.nif', 'meshes\\Arch/a.NIF', 'Data\\Meshes\\arch\\\\a.nif', '\\arch\\a.nif'): self.assertEqual(bsa.norm(p), A, p)


@unittest.skipIf(lz4 is None, 'lz4 not installed')
class Order(unittest.TestCase):
    def build(self, tmp):
        """A list: the mod High above the mod Low; plugins early.esp, late.esp (load order) and an ini archive."""
        game = os.path.join(tmp, 'Game Root'); data = os.path.join(game, 'Data'); mods = os.path.join(tmp, 'mods')
        prof = os.path.join(tmp, 'profiles', 'P')
        put(os.path.join(tmp, 'ModOrganizer.ini'), '[General]\ngamePath=@ByteArray(%s)\n' % game.replace('/', '\\\\'))
        put(os.path.join(prof, 'modlist.txt'), '+High\n+Low\n-Off\n')
        put(os.path.join(prof, 'plugins.txt'), '*early.esp\n*late.esp\noff.esp\n')
        put(os.path.join(prof, 'skyrim.ini'), '[Archive]\nsResourceArchiveList=Skyrim - Meshes0.bsa\n')
        for n, m in (('Skyrim.esm', 'Low'), ('early.esp', 'Low'), ('late.esp', 'High'), ('off.esp', 'High')): put(os.path.join(mods, m, n), 'x')
        ar = lambda mod, name, files, v=105: put(os.path.join(mod, name), S.bsa(v, {k: t.encode() for k, t in files.items()}, True))
        ar(data, 'Skyrim - Meshes0.bsa', {A: 'ini', B: 'ini', C: 'ini', 'meshes\\d.nif': 'ini'})
        ar(os.path.join(mods, 'Low'), 'early.bsa', {A: 'early', B: 'early', C: 'early'})
        ar(os.path.join(mods, 'High'), 'late.bsa', {B: 'late', C: 'late'}, 104)
        ar(os.path.join(mods, 'Low'), 'late.bsa', {B: 'shadowed archive'})          # the same file name in a lower mod is not seen
        ar(os.path.join(mods, 'High'), 'off.bsa', {A: 'off'})                        # its plugin is not active
        ar(os.path.join(mods, 'Off'), 'early - textures.bsa', {A: 'disabled mod'})
        put(os.path.join(mods, 'Low', 'Meshes', 'Rock', 'C.nif'), 'loose low')
        put(os.path.join(mods, 'High', 'meshes', 'rock', 'c.nif'), 'loose high')
        return bsa.Source.for_list(tmp, 'P')

    def test_order(self):
        with tempfile.TemporaryDirectory() as tmp:
            s = self.build(tmp)
            self.assertEqual(s.errors, [])
            self.assertEqual(s.open_model('arch\\a.nif'), b'early')          # a plugin archive beats the ini's
            self.assertEqual(s.open_model('Arch\\B.nif'), b'late')           # the later plugin beats the earlier
            self.assertEqual(s.open_model('rock\\c.nif'), b'loose high')     # loose beats archives, the higher mod's loose file wins
            self.assertEqual(s.open_model('d.nif'), b'ini')
            self.assertIsNone(s.open_model('nothing.nif'))
            self.assertTrue(s.where('arch\\b.nif').endswith(os.path.join('High', 'late.bsa')))
            self.assertEqual(s.unloaded, ['off.bsa'])

    def test_custom_ini_overrides(self):
        with tempfile.TemporaryDirectory() as tmp:
            a, b = os.path.join(tmp, 'a.ini'), os.path.join(tmp, 'b.ini')
            put(a, '[Archive]\nsResourceArchiveList=One.bsa, Two.bsa\nsResourceArchiveList2=Three.bsa\n'); put(b, '[Archive]\nsResourceArchiveList=Four.bsa\n')
            self.assertEqual(bsa.ini_archives([a, b, os.path.join(tmp, 'no.ini')]), ['Four.bsa', 'Three.bsa'])

    def test_broken_archive_is_reported(self):
        with tempfile.TemporaryDirectory() as tmp:
            put(os.path.join(tmp, 'p.bsa'), b'BSA\0' + bytes(8))
            s = bsa.Source([tmp], ['p.esp'])
            self.assertEqual(len(s.errors), 1); self.assertIsNone(s.open_model('a.nif'))


@unittest.skipIf(lz4 is None, 'lz4 not installed')
class Reported(unittest.TestCase):
    def test_a_folder_that_cannot_be_listed_is_reported(self):
        with tempfile.TemporaryDirectory() as tmp:
            put(os.path.join(tmp, 'file'), b'x')
            s = bsa.Source([os.path.join(tmp, 'overwrite'), os.path.join(tmp, 'gone mod'), os.path.join(tmp, 'file')], [])
            self.assertEqual([os.path.basename(p) for p, _m in s.errors], ['gone mod', 'file'])      # MO2 makes overwrite only on demand

    def test_an_ini_without_archive_lists_is_reported(self):
        with tempfile.TemporaryDirectory() as tmp:
            Order.build(self, tmp)
            put(os.path.join(tmp, 'profiles', 'P', 'skyrim.ini'), '[General]\n')
            s = bsa.Source.for_list(tmp, 'P')
            self.assertEqual(len(s.errors), 1); self.assertIn('Archive', s.errors[0][1])


if __name__ == '__main__': unittest.main()
