"""Generic sharing fixtures: nested files, arbitrary slots, unsafe packages.
Host mounts are simulated; they are not evidence of game-level compatibility.
"""
import ctypes
import hashlib
import io
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import zipfile
import test_portable

ROOT=Path(__file__).resolve().parents[1]

def zip_bytes(files):
    b=io.BytesIO()
    with zipfile.ZipFile(b,'w',compression=zipfile.ZIP_STORED) as z:
        for name,data in files:z.writestr(name,data)
    data=bytearray(b.getvalue());pos=struct.unpack_from('<I',data,len(data)-6)[0]
    while data[pos:pos+4]==b'PK\x01\x02':
        struct.pack_into('<I',data,pos+38,0)
        name,extra,comment=struct.unpack_from('<HHH',data,pos+28);pos+=46+name+extra+comment
    return bytes(data)

def portable(inner=None,slots=('save1','profile'),title='PPSA10528',version='01.000.002',firmware='07000000'):
    inner=inner if inner is not None else zip_bytes([('folder/progress.bin',b'shared'),('settings.dat',b'config'),('empty',b'')])
    manifest=f'FORMAT=PSCLOUD_PORTABLE_GAME_V1\nTITLE={title}\nSOURCE_FIRMWARE={firmware}\nGAME_VERSION={version}\nSLOTS={len(slots)}\n'
    for i,slot in enumerate(slots):manifest+=f'SLOT={i}:{slot}:8192:{hashlib.sha256(inner).hexdigest()}\n'
    return zip_bytes([('manifest.txt',manifest.encode())]+[(f'slot-{i}.zip',inner) for i in range(len(slots))])

class ShareOptions(ctypes.Structure):
    _fields_=[('only',ctypes.c_char_p),('allow_version',ctypes.c_int),('skip_missing',ctypes.c_int),('create_missing',ctypes.c_int),('not_installed',ctypes.c_int),('into',ctypes.c_char_p),('live',ctypes.c_int),('system_root',ctypes.c_char_p),('result',ctypes.c_void_p),('sync_file',ctypes.c_char_p),('source_current',ctypes.c_void_p),('edit_revision',ctypes.c_char_p)]

class GenericSharingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sources=['ps5/backup.c']+[f'ps5/common/{n}.c' for n in ('sharing','gamestatus','slotcreate','mount','restore','zip','log','snapshot','savemeta','appmeta')]
        subprocess.run(['cc','-O2','-std=c11','-Wall','-Wextra','-Werror','-fPIC','-shared','-DPSCLOUD_HOST_TEST','-DPSCLOUD_BACKUP_EMBEDDED',*[str(ROOT/p) for p in sources],'-o',str(ROOT/'sharing-host.so'),'-lcrypto','-lsqlite3'],check=True)
        cls.lib=ctypes.CDLL(str(ROOT/'sharing-host.so'))
        cls.lib.pscloud_share_validate.argtypes=[ctypes.c_void_p,ctypes.c_size_t,ctypes.c_char_p]
        cls.lib.pscloud_share_game.argtypes=[ctypes.c_char_p]*5+[ctypes.c_int,ctypes.c_void_p,ctypes.c_size_t,ctypes.c_void_p,ctypes.c_void_p,ctypes.c_void_p]
        cls.lib.pscloud_share_error.restype=ctypes.c_char_p

    def validate(self,data,title=b'PPSA10528'):
        return self.lib.pscloud_share_validate(ctypes.create_string_buffer(data),len(data),title)

    def test_sync_times_cover_exact_archive_slots_once(self):
        package=portable()
        check=self.lib.pscloud_share_validate_times
        check.argtypes=[ctypes.c_void_p,ctypes.c_size_t,ctypes.c_char_p,ctypes.c_char_p]
        def valid(times):
            return not check(ctypes.create_string_buffer(package),len(package),b'PPSA10528',times)
        self.assertTrue(valid(b'profile:2;save1:1'))
        self.assertTrue(valid(b'save1:2;profile:1'))
        for times in (b'',b'profile:1',b'save1:1;save1:2',b'save1:1;other:2',b'profile:1;save1:2;extra:3',
                      b'profile:1;save1:2;',b'profile:1;save1:0',b'profile:1;save1:99999999999999999999'):
            with self.subTest(times=times):self.assertFalse(valid(times))

    def test_general_nested_multiple_slot_package(self):
        self.assertEqual(self.validate(portable()),0)
        self.assertEqual(self.validate(portable(slots=('different_slot_0',))),0)

    def test_rejects_traversal_metadata_duplicates_and_conflicting_paths(self):
        for files in ([('../bad',b'x')],[('sce_sys/param.sfo',b'x')],[('a',b'x'),('a',b'y')],[('a',b'x'),('a/file',b'y')],[('/absolute',b'x')],[('a//b',b'x')],[('.pscloud-new',b'x')]):
            with self.subTest(files=files):self.assertNotEqual(self.validate(portable(zip_bytes(files))),0)

    def test_rejects_wrong_game_duplicate_slots_and_corruption(self):
        self.assertNotEqual(self.validate(portable(),b'PPSA99999'),0)
        self.assertNotEqual(self.validate(portable(slots=('save1','save1'))),0)
        self.assertNotEqual(self.validate(portable()[:-1]),0)
        data=bytearray(portable());data[50]^=1;self.assertNotEqual(self.validate(bytes(data)),0)

    def fixture(self,base,version='01.000.002',slots=('save1','profile'),capacity=8192):
        home=base/'home';root=base/'root';root.mkdir();meta=base/'meta/PPSA10528';meta.mkdir(parents=True)
        (meta/'param.json').write_text(json.dumps({'contentVersion':version}))
        live=home/'179a0cd8/savedata_prospero/PPSA10528';live.mkdir(parents=True);payload=base/'payload';metadata=[]
        for i,slot in enumerate(slots):
            (live/('sdimg_'+slot)).write_bytes(b'\x02'+b'\0'*(capacity-1))
            test_portable.PortableTests.sfo(self,payload/slot,slot,b'\x77'*8)
            sfo=payload/slot/'sce_sys/param.sfo';sfo.write_bytes(sfo.read_bytes().replace(b'PPSA02433',b'PPSA10528'));metadata.append(sfo.read_bytes())
            (payload/slot/'stale-file').write_bytes(b'not shared')
        return home,root,base/'meta',live,payload,metadata

    def run_share(self,fixture,mode,data=None,only=None,allow_version=False,skip_missing=False):
        home,root,meta,live,payload,_=fixture
        old=os.environ.get('PSCLOUD_TEST_GENERIC_PAYLOADS');os.environ['PSCLOUD_TEST_GENERIC_PAYLOADS']=str(payload)
        try:
            published=ctypes.create_string_buffer(128);sha=ctypes.create_string_buffer(65);buf=ctypes.create_string_buffer(data) if data else None
            options=ShareOptions(only,int(allow_version),int(skip_missing)) if (only or allow_version or skip_missing) else None
            result=self.lib.pscloud_share_game(str(home).encode(),str(root).encode(),str(meta).encode(),b'179a0cd8',b'PPSA10528',mode,buf,len(data) if data else 0,ctypes.byref(options) if options else None,published,sha)
            return result,published.value.decode(),sha.value.decode()
        finally:
            if old is None:os.environ.pop('PSCLOUD_TEST_GENERIC_PAYLOADS',None)
            else:os.environ['PSCLOUD_TEST_GENERIC_PAYLOADS']=old

    def test_stage_check_preserves_live_keys_metadata_and_imports_all_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp))
            for slot in ('save1','profile'):
                (f[4]/slot/'folder').mkdir();(f[4]/slot/'folder/progress.bin').write_bytes(b'old');(f[4]/slot/'folder/progress.bin').chmod(0o640)
            self.assertEqual(self.run_share(f,1,portable())[0],0)
            for i,slot in enumerate(('save1','profile')):
                self.assertEqual((f[3]/('sdimg_'+slot)).read_bytes(),b'\x02'+b'\0'*8191)
                self.assertEqual((f[4]/slot/'sce_sys/param.sfo').read_bytes(),f[5][i])
                self.assertEqual((f[4]/slot/'folder/progress.bin').read_bytes(),b'shared')
                self.assertEqual((f[4]/slot/'folder/progress.bin').stat().st_mode&0o777,0o640)
                self.assertFalse((f[4]/slot/'stale-file').exists())
            self.assertFalse((f[1]/'.mount-active').exists())
            self.assertFalse(list(f[1].glob('portable-stage-*')))

    def test_version_and_missing_slot_refused_before_mount_by_default(self):
        for kwargs,reason in (({'version':'02.000.000'},b'allow a different game version'),({'slots':('save1',)},b'no save slot profile')):
            with self.subTest(kwargs=kwargs),tempfile.TemporaryDirectory() as tmp:
                f=self.fixture(Path(tmp),**kwargs);self.assertNotEqual(self.run_share(f,1,portable())[0],0)
                self.assertIn(reason,self.lib.pscloud_share_error())
                self.assertFalse(list(f[1].glob('portable-stage-*')))

    def test_smaller_receiver_container_is_tried_on_staged_copy(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp),capacity=4096);self.assertEqual(self.run_share(f,1,portable())[0],0)
            for slot in ('save1','profile'):self.assertEqual((f[3]/('sdimg_'+slot)).read_bytes(),b'\x02'+b'\0'*4095)

    def test_older_package_version_allowed_only_on_request_newer_never(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp),version='02.000.000')
            self.assertNotEqual(self.run_share(f,1,portable())[0],0)
            self.assertEqual(self.run_share(f,1,portable(),allow_version=True)[0],0)
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp),version='01.000.001')
            self.assertNotEqual(self.run_share(f,1,portable(),allow_version=True)[0],0)
            self.assertIn(b'update the game first',self.lib.pscloud_share_error())

    def test_skip_missing_slots_imports_the_rest_and_refuses_when_none_match(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp),slots=('save1',))
            self.assertEqual(self.run_share(f,1,portable(),skip_missing=True)[0],0)
            self.assertEqual((f[4]/'save1/folder/progress.bin').read_bytes(),b'shared')
            self.assertFalse((f[4]/'profile').exists())
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp),slots=('other',))
            self.assertNotEqual(self.run_share(f,1,portable(),skip_missing=True)[0],0)
            self.assertIn(b'None of the package save slots',self.lib.pscloud_share_error())
            self.assertFalse(list(f[1].glob('portable-stage-*')))

    def test_skip_missing_live_restore_replaces_only_present_slots(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp),slots=('save1',))
            self.assertEqual(self.run_share(f,2,portable(),skip_missing=True)[0],0)
            self.assertFalse((f[1]/'.restore-active').exists())
            self.assertEqual(list(f[3].glob('.pscloud-*')),[])
            self.assertEqual(sorted(p.name for p in f[3].iterdir()),['sdimg_save1'])

    def test_uninstalled_source_exports_unknown_version_that_needs_permission(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp));(f[2]/'PPSA10528/param.json').unlink()
            result,file,_=self.run_share(f,0);self.assertEqual(result,0)
            data=(f[1]/'share'/file).read_bytes();self.assertEqual(self.validate(data),0)
            with zipfile.ZipFile(io.BytesIO(data)) as z:self.assertIn(b'GAME_VERSION=unknown\n',z.read('manifest.txt'))
            self.assertNotEqual(self.run_share(f,1,data)[0],0)
            self.assertIn(b'Install this game',self.lib.pscloud_share_error())
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp))
            self.assertNotEqual(self.run_share(f,1,data)[0],0)
            self.assertIn(b'unknown',self.lib.pscloud_share_error())
            self.assertEqual(self.run_share(f,1,data,allow_version=True)[0],0)

    def test_export_inventory_and_no_foreign_metadata(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp));result,file,sha=self.run_share(f,0);self.assertEqual(result,0)
            data=(f[1]/'share'/file).read_bytes();self.assertEqual(hashlib.sha256(data).hexdigest(),sha);self.assertEqual(self.validate(data),0)
            with zipfile.ZipFile(io.BytesIO(data)) as z:
                self.assertEqual(z.namelist(),['manifest.txt','slot-0.zip','slot-1.zip','sys-0.zip','sys-1.zip'])
                for slot in z.namelist()[1:]:
                    with zipfile.ZipFile(io.BytesIO(z.read(slot))) as inner:self.assertFalse(any('sce_sys' in n for n in inner.namelist()))

    def test_packages_from_any_firmware_accepted_and_malformed_firmware_rejected(self):
        for firmware in ('01000000','04510000','09600000','11400000','13600000','14230000'):
            with self.subTest(firmware=firmware):self.assertEqual(self.validate(portable(firmware=firmware)),0)
        for firmware in ('00000000','1a000000','091a0000','11400001'):
            with self.subTest(firmware=firmware):self.assertNotEqual(self.validate(portable(firmware=firmware)),0)

    def test_untested_firmware_exports_and_checks_with_its_own_firmware_recorded(self):
        old=os.environ.get('PSCLOUD_TEST_FIRMWARE')
        try:
            for firmware in ('09600000','14230000'):
                with self.subTest(firmware=firmware):
                    os.environ['PSCLOUD_TEST_FIRMWARE']=firmware
                    with tempfile.TemporaryDirectory() as tmp:
                        f=self.fixture(Path(tmp));result,file,_=self.run_share(f,0);self.assertEqual(result,0)
                        with zipfile.ZipFile(io.BytesIO((f[1]/'share'/file).read_bytes())) as z:self.assertIn('SOURCE_FIRMWARE='+firmware+'\n',z.read('manifest.txt').decode())
                    with tempfile.TemporaryDirectory() as tmp:
                        f=self.fixture(Path(tmp));self.assertEqual(self.run_share(f,1,portable(firmware='13600000'))[0],0)
                        self.assertEqual((f[3]/'sdimg_save1').read_bytes(),b'\x02'+b'\0'*8191)
            os.environ['PSCLOUD_TEST_FIRMWARE']='1a000000'
            with tempfile.TemporaryDirectory() as tmp:
                f=self.fixture(Path(tmp));self.assertNotEqual(self.run_share(f,0)[0],0)
                self.assertIn(b'firmware',self.lib.pscloud_share_error())
        finally:
            if old is None:os.environ.pop('PSCLOUD_TEST_FIRMWARE',None)
            else:os.environ['PSCLOUD_TEST_FIRMWARE']=old

    def test_export_can_select_slots_and_refuses_bad_selection(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp));result,file,_=self.run_share(f,0,only=b'profile');self.assertEqual(result,0)
            data=(f[1]/'share'/file).read_bytes();self.assertEqual(self.validate(data),0)
            with zipfile.ZipFile(io.BytesIO(data)) as z:
                self.assertEqual(z.namelist(),['manifest.txt','slot-0.zip','sys-0.zip'])
                self.assertIn(b'SLOT=0:profile:',z.read('manifest.txt'))
                self.assertNotIn(b'save1',z.read('manifest.txt'))
        for only in (b'missing',b'save1,save1',b'save1,../x',b',',b'save1,missing'):
            with self.subTest(only=only),tempfile.TemporaryDirectory() as tmp:
                f=self.fixture(Path(tmp));self.assertNotEqual(self.run_share(f,0,only=only)[0],0)
                self.assertEqual(list((f[1]/'share').glob('portable-*.zip')) if (f[1]/'share').exists() else [],[])
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp));self.assertNotEqual(self.run_share(f,1,portable(),only=b'save1')[0],0)

    def test_failed_unmount_retains_marker(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp));os.environ['PSCLOUD_TEST_UNMOUNT_FAIL']='1'
            try:self.assertNotEqual(self.run_share(f,1,portable())[0],0)
            finally:os.environ.pop('PSCLOUD_TEST_UNMOUNT_FAIL')
            self.assertTrue((f[1]/'.mount-active').exists())

    def test_system_memory_layout_without_identity_fields_is_supported(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp),slots=('sce_sdmemory',))
            sfo=f[4]/'sce_sdmemory/sce_sys/param.sfo'
            # Valid SFO table with one non-identity field, not a truncated file.
            key=b'TITLE\0';value=b'Memory\0'
            sfo.write_bytes(struct.pack('<IIIII',0x46535000,0x101,36,36+len(key),1)+struct.pack('<HHIII',0,0x0204,len(value),len(value),0)+key+value)
            before=sfo.read_bytes()
            self.assertEqual(self.run_share(f,1,portable(slots=('sce_sdmemory',)))[0],0)
            self.assertEqual(sfo.read_bytes(),before)

    def test_valid_metadata_without_identity_uses_local_container_anchor(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp),slots=('save1',));sfo=f[4]/'save1/sce_sys/param.sfo'
            sfo.write_bytes(struct.pack('<IIIII',0x46535000,0x101,20,20,0))
            self.assertEqual(self.run_share(f,1,portable(slots=('save1',)))[0],0)

    def test_system_memory_zero_placeholder_and_corrupt_metadata(self):
        for corrupt in (False,True):
            with self.subTest(corrupt=corrupt),tempfile.TemporaryDirectory() as tmp:
                f=self.fixture(Path(tmp),slots=('sce_sdmemory',));sfo=f[4]/'sce_sdmemory/sce_sys/param.sfo'
                data=b'\0'*3072
                if corrupt:data=b'\0PSF'+data[4:]
                sfo.write_bytes(data)
                self.assertEqual(self.run_share(f,1,portable(slots=('sce_sdmemory',)))[0]!=0,corrupt)
                self.assertEqual(sfo.read_bytes(),data)

    def test_opaque_metadata_on_arbitrary_slots_is_preserved(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp),slots=('arbitrary_game_slot',));sfo=f[4]/'arbitrary_game_slot/sce_sys/param.sfo'
            data=b'opaque layout'+b'\0'*400;sfo.write_bytes(data)
            self.assertEqual(self.run_share(f,1,portable(slots=('arbitrary_game_slot',)))[0],0)
            self.assertEqual(sfo.read_bytes(),data)

    def test_readable_wrong_identity_and_metadata_symlink_are_rejected(self):
        for link in (False,True):
            with self.subTest(link=link),tempfile.TemporaryDirectory() as tmp:
                f=self.fixture(Path(tmp),slots=('save1',));sys=f[4]/'save1/sce_sys'
                if link:(sys/'external').symlink_to(f[3]/'sdimg_save1')
                else:
                    sfo=sys/'param.sfo';sfo.write_bytes(sfo.read_bytes().replace(b'PPSA10528',b'PPSA99999'))
                self.assertNotEqual(self.run_share(f,1,portable(slots=('save1',)))[0],0)

    def test_metadata_guard_covers_non_sfo_files_and_nested_names(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp),slots=('save1',));sys=f[4]/'save1/sce_sys';(sys/'nested').mkdir();extra=sys/'nested/account.bin';extra.write_bytes(b'local metadata')
            self.lib.pscloud_save_meta_local.argtypes=[ctypes.c_int,ctypes.c_void_p,ctypes.c_void_p]
            def guard():
                fd=os.open(f[4]/'save1',os.O_RDONLY|os.O_DIRECTORY);meta=ctypes.create_string_buffer(256);hash=ctypes.create_string_buffer(65)
                try:self.assertEqual(self.lib.pscloud_save_meta_local(fd,meta,hash),0);return hash.value
                finally:os.close(fd)
            before=guard();extra.write_bytes(b'changed metadata');self.assertNotEqual(guard(),before)

    def test_only_the_three_newest_restore_safety_copies_are_kept_per_game(self):
        with tempfile.TemporaryDirectory() as tmp:
            f=self.fixture(Path(tmp))
            for i in range(5):
                self.assertEqual(self.run_share(f,2,portable())[0],0)
                for d in f[1].glob('rollback/restore-*'):os.utime(d,(1000+i*10,1000+i*10)) if d.stat().st_mtime>2000 else None
            self.assertEqual(len(list(f[1].glob('rollback/restore-PPSA10528-179a0cd8-*'))),3)

    def test_restore_and_partial_rollback_retain_recovery_copies(self):
        for failure in (False,True):
            with self.subTest(failure=failure),tempfile.TemporaryDirectory() as tmp:
                f=self.fixture(Path(tmp))
                if failure:os.environ['PSCLOUD_TEST_GENERIC_COMMIT_FAIL']='1'
                try:result=self.run_share(f,2,portable())[0]
                finally:os.environ.pop('PSCLOUD_TEST_GENERIC_COMMIT_FAIL',None)
                self.assertEqual(result!=0,failure)
                if failure:self.assertEqual(len(list(f[1].glob('portable-stage-*/before-*.img'))),2)
                else:
                    # A completed replace keeps only the originals, labelled, under rollback/.
                    kept=list(f[1].glob('rollback/restore-PPSA10528-179a0cd8-*'));self.assertEqual(len(kept),1)
                    self.assertEqual(sorted(p.name for p in kept[0].iterdir()),['before-0.img','before-1.img','info.txt'])
                    self.assertIn('TITLE=PPSA10528',(kept[0]/'info.txt').read_text());self.assertFalse(list(f[1].glob('portable-stage-*')))
                self.assertFalse((f[1]/'.restore-active').exists())
                self.assertEqual(list(f[3].glob('.pscloud-*')),[])
                if failure:
                    for slot in ('save1','profile'):self.assertEqual((f[3]/('sdimg_'+slot)).read_bytes(),b'\x02'+b'\0'*8191)
