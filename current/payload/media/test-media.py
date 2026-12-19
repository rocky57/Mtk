#!/usr/bin/env python3
"""Exercise production image decoders, media handover and photo/night UI.

Uses host libraries, not an emulated camera/display/audio device. Test images
and the short silent MP3 below are synthetic fixtures. No Pillow is required.
Termux: pkg install clang pkg-config libjpeg-turbo libpng mpg123
Debian: libjpeg-dev libpng-dev libmpg123-dev and a C compiler.
"""
from pathlib import Path
import base64, json, os, shlex, shutil, struct, subprocess, tempfile, time, unittest, zlib

P = Path(__file__).resolve().parent.parent
FIXTURES = {'silence.mp3': 'SUQzBAAAAAAAIlRTU0UAAAAOAAADTGF2ZjYxLjcuMTAzAAAAAAAAAAAAAAD/+1AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABJbmZvAAAADwAAAAYAAAW1AEhISEhISEhISEhISEhISEhtbW1tbW1tbW1tbW1tbW1tbZKSkpKSkpKSkpKSkpKSkpK2tra2tra2tra2tra2tra2ttvb29vb29vb29vb29vb29vb/////////////////////wAAAABMYXZjNjEuMTkAAAAAAAAAAAAAAAAkBBQAAAAAAAAFtXSA3ugAAAAAAAAAAAAAAAAAAAAA//tQZAAP8AAAaQAAAAgAAA0gAAABAAABpAAAACAAADSAAAAETEFNRVVVVUxBTUUzLjEwMFVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVf/7UmRWD/AAAGkAAAAIAAANIAAAAQAAAaQAAAAgAAA0gAAABFVVVVVVVVVVTEFNRTMuMTAwVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVV//tSZKkP8AAAaQAAAAgAAA0gAAABAAABpAAAACAAADSAAAAEVVVVVVVVVVVMQU1FMy4xMDBVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVX/+1JkqQ/wAABpAAAACAAADSAAAAEAAAGkAAAAIAAANIAAAARVVVVVVVVVVUxBTUUzLjEwMFVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVf/7UmSpD/AAAGkAAAAIAAANIAAAAQAAAaQAAAAgAAA0gAAABFVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVV//tSZKkP8AAAaQAAAAgAAA0gAAABAAABpAAAACAAADSAAAAEVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVU=', 'adam7.png': 'iVBORw0KGgoAAAANSUhEUgAAACAAAAAUBAMAAAFpuBLqAAAAIGNIUk0AAHomAACAhAAA+gAAAIDoAAB1MAAA6mAAADqYAAAXcJy6UTwAAAAPUExURf8AAAD/AAAA////AP////VOnc8AAAABYktHRASPaNlRAAAAB3RJTUUH6gwNFSoaxHXzUQAAAEJJREFUGNNjYBBkACIlYwYEg0EQSCsZQ1kIAiwGlQAJgMWhDCUlkARYHp2BqRgPA4852E2G6YQbQ6mAEhQYQwE1BADsqh/hYuEGYgAAACV0RVh0ZGF0ZTpjcmVhdGUAMjAyNi0xMi0xM1QyMTo0MjoyNiswMDowMGjx8qQAAAAldEVYdGRhdGU6bW9kaWZ5ADIwMjYtMTItMTNUMjE6NDI6MjYrMDA6MDAZrEoYAAAAKHRFWHRkYXRlOnRpbWVzdGFtcAAyMDI2LTEyLTEzVDIxOjQyOjI2KzAwOjAwTrlrxwAAAABJRU5ErkJggg==', 'corners.jpg': '/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAAEBAQEBAQEBAQEBAQEBAQIBAQEBAQIBAQECAgICAgICAgIDAwQDAwMDAwICAwQDAwQEBAQEAgMFBQQEBQQEBAT/2wBDAQEBAQEBAQIBAQIEAwIDBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAT/wAARCAAUACADAREAAhEBAxEB/8QAHwAAAQUBAQEBAQEAAAAAAAAAAAECAwQFBgcICQoL/8QAtRAAAgEDAwIEAwUFBAQAAAF9AQIDAAQRBRIhMUEGE1FhByJxFDKBkaEII0KxwRVS0fAkM2JyggkKFhcYGRolJicoKSo0NTY3ODk6Q0RFRkdISUpTVFVWV1hZWmNkZWZnaGlqc3R1dnd4eXqDhIWGh4iJipKTlJWWl5iZmqKjpKWmp6ipqrKztLW2t7i5usLDxMXGx8jJytLT1NXW19jZ2uHi4+Tl5ufo6erx8vP09fb3+Pn6/8QAHwEAAwEBAQEBAQEBAQAAAAAAAAECAwQFBgcICQoL/8QAtREAAgECBAQDBAcFBAQAAQJ3AAECAxEEBSExBhJBUQdhcRMiMoEIFEKRobHBCSMzUvAVYnLRChYkNOEl8RcYGRomJygpKjU2Nzg5OkNERUZHSElKU1RVVldYWVpjZGVmZ2hpanN0dXZ3eHl6goOEhYaHiImKkpOUlZaXmJmaoqOkpaanqKmqsrO0tba3uLm6wsPExcbHyMnK0tPU1dbX2Nna4uPk5ebn6Onq8vP09fb3+Pn6/9oADAMBAAIRAxEAPwD8X6/ynP8Av4CgD+lCv8tz/wAK8KAP4lf+F8/Ff/oav/KHpv8A8j1/6on/ABRL/Zi/9Gy/8zXEP/z2P+9j/ir3+0S/6OH/AOYnI/8A52B/wvn4r/8AQ1f+UPTf/kej/iiX+zF/6Nl/5muIf/nsH/FXv9ol/wBHD/8AMTkf/wA7D/Uy/wCGPP2c/wDonf8A5d2u/wDybX/jZ/8AEcfFH/oaf+UMP/8AKT+J/wDilv8AQS/6IX/zJ5z/APPAP+GPP2c/+id/+Xdrv/ybR/xHHxR/6Gn/AJQw/wD8pD/ilv8AQS/6IX/zJ5z/APPA/wAm+v8A3oD8vCgD/Yor/wAAc/1QCgD/2Q==', 'corners.png': 'iVBORw0KGgoAAAANSUhEUgAAACAAAAAUCAIAAABj86gYAAAANElEQVR4nGP8z0AaYCRRAxOJ5pMMRi0YtWDUAgYGRgYG0rLm//+MJKkf+kE0asGoBUPAAgB67QUk+/dP6wAAAABJRU5ErkJggg==', 'progressive.jpg': '/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAAEBAQEBAQEBAQEBAQEBAQIBAQEBAQIBAQECAgICAgICAgIDAwQDAwMDAwICAwQDAwQEBAQEAgMFBQQEBQQEBAT/2wBDAQEBAQEBAQIBAQIEAwIDBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAT/wgARCAAUACADAREAAhEBAxEB/8QAFwABAQEBAAAAAAAAAAAAAAAAAAoJCP/EABkBAQADAQEAAAAAAAAAAAAAAAAICQoGB//aAAwDAQACEAMQAAAB4vinf4NKIt4VxiVqivsFTONnxMSb70OXFimAOVA//8QAGRAAAQUAAAAAAAAAAAAAAAAAAAUGFRYg/9oACAEBAAEFAsTyqTyqU9uFPbmf/8QAHREAAAUFAAAAAAAAAAAAAAAAAAQYpNQHCCBVVv/aAAgBAwEBPwHBXtxPQtCMYK9uJ6FoRjBLdCdE5OSAluhOicnJGP8A/8QAIREAAAENAAAAAAAAAAAAAAAAAAMFBggWGCBUVqKk0tT/2gAIAQIBAT8BgclVipnNOHWHJVYqZzTh1huEomrCegbhKJqwnpD/AP/EABsQAAEEAwAAAAAAAAAAAAAAAAMAIDTSNaOk/9oACAEBAAY/AmStA6qVoHVY7rPdY7rPdv8A/8QAFBABAAAAAAAAAAAAAAAAAAAAMP/aAAgBAQABPyFGmpJP/9oADAMBAAIAAwAAABAAAAAAD//EABQRAQAAAAAAAAAAAAAAAAAAADD/2gAIAQMBAT8QSmlZb//EABQRAQAAAAAAAAAAAAAAAAAAADD/2gAIAQIBAT8QQorTT//EABQQAQAAAAAAAAAAAAAAAAAAADD/2gAIAQEAAT8QTDCOP//Z'}
HEADER = b'P6\n1024 600\n255\n'


def run(args, **kw):
    return subprocess.run([str(x) for x in args], capture_output=True, text=True, timeout=30, **kw)


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)


def png(width, height, depth, color, rows, extra=b''):
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, depth, color, 0, 0, 0))
            + extra + chunk(b'IDAT', zlib.compress(b''.join(b'\0' + row for row in rows))) + chunk(b'IEND', b''))


def pixel(data, x, y):
    n = len(HEADER) + (y * 1024 + x) * 3
    return tuple(data[n:n+3])


class MediaTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix='pd10-media-test-')
        cls.t = Path(cls.tmp.name)
        cls.binary = cls.t / 'pd10-media'
        cls.ui = cls.t / 'nano-home'
        compiler = shlex.split(os.environ.get('HOSTCC', os.environ.get('CC', 'cc')))
        cflags = shlex.split(os.environ.get('PD10_MEDIA_TEST_CFLAGS', ''))
        libs = shlex.split(os.environ.get('PD10_MEDIA_TEST_LIBS', ''))
        if not libs:
            if not shutil.which('pkg-config'):
                raise RuntimeError('Install pkg-config, libjpeg, libpng and mpg123 development packages')
            pkgs = ['libjpeg', 'libpng', 'libmpg123']
            result = run(['pkg-config', '--cflags', *pkgs])
            if result.returncode:
                raise RuntimeError('Missing media development packages:\n' + result.stderr)
            cflags += shlex.split(result.stdout)
            result = run(['pkg-config', '--libs', *pkgs])
            if result.returncode:
                raise RuntimeError('Missing media linker packages:\n' + result.stderr)
            libs = shlex.split(result.stdout)
        flags = ['-std=c99', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation']
        result = run([*compiler, *flags, *cflags, P/'media/pd10-media.c', *libs, '-lm', '-pthread', '-ldl', '-o', cls.binary])
        if result.returncode:
            raise RuntimeError('Production media compilation failed:\n' + result.stdout + result.stderr)
        result = run([*compiler, *flags, '-DNANO_HOST_TEST', P/'home/nano-home.c', '-o', cls.ui])
        if result.returncode:
            raise RuntimeError('Production UI compilation failed:\n' + result.stdout + result.stderr)
        cls.large_jpeg=cls.t/'large-jpeg'
        result=run([*compiler,*flags,*cflags,P/'media/test-large-jpeg.c',*libs,'-o',cls.large_jpeg])
        if result.returncode:
            raise RuntimeError('Large JPEG generator compilation failed:\n'+result.stderr)
        for name, data in FIXTURES.items():
            (cls.t / name).write_bytes(base64.b64decode(data))
        cls.helper = cls.t / 'worker.sh'
        cls.helper.write_text(r'''worker=$1; log=$2; media=$3; cardroot=$4; action=$5; input=${6:-}
set -- --library
. "$worker"
BB=command; LOG=$log; SLIDES=$LOG/slides; MEDIA=$media; ROOT=$cardroot; PCM=$LOG/no-pcm-device; stopfile=$LOG/media-stop
photo_seen=0; photo_decoded=0; photo_failed=0; photo_format=none; photo_error=none
case "$action" in
 photo) try_photo "$input";;
 scan) audio_files=0; scan_audio; printf '%s\n' "$audio_files";;
 audio) audio_loop;;
 main) main;;
esac
''')

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def setUp(self):
        self.case = Path(tempfile.mkdtemp(prefix='case-', dir=self.t))
        self.out = self.case / 'frame.ppm'

    def decode(self, data, name='input.image', ok=True):
        source = self.case / name
        source.write_bytes(data)
        result = run([self.binary, 'photo', source, self.out])
        if ok:
            self.assertEqual(result.returncode, 0, result.stderr)
            data = self.out.read_bytes()
            self.assertTrue(data.startswith(HEADER))
            self.assertEqual(len(data), len(HEADER) + 1024*600*3)
            return data
        self.assertNotEqual(result.returncode, 0, result.stdout)
        return result

    def near(self, got, want, tolerance=6):
        self.assertEqual(len(got), 3)
        self.assertTrue(all(abs(a-b) <= tolerance for a,b in zip(got,want)), (got,want))

    def test_jpeg_and_progressive(self):
        for name in ('corners.jpg', 'progressive.jpg'):
            with self.subTest(name=name):
                d=self.decode((self.t/name).read_bytes())
                self.near(pixel(d,272,150),(255,0,0)); self.near(pixel(d,752,450),(255,255,0))
                self.assertEqual(pixel(d,0,300),(0,0,0))

    def test_large_4640x3472_baseline_and_progressive(self):
        for progressive in (0,1):
            with self.subTest(progressive=progressive):
                source=self.case/'large.jpg'
                result=run([self.large_jpeg,source,str(progressive)])
                self.assertEqual(result.returncode,0,result.stderr)
                d=self.decode(source.read_bytes(),name='large-input.jpg')
                self.near(pixel(d,512,300),(203,80,35))
                self.assertEqual(pixel(d,0,300),(0,0,0))

    def test_all_exif_orientations(self):
        R,G,B,Y=(255,0,0),(0,255,0),(0,0,255),(255,255,0)
        expected=[(R,G,B,Y),(G,R,Y,B),(Y,B,G,R),(B,Y,R,G),(R,B,G,Y),(B,R,Y,G),(Y,G,B,R),(G,Y,R,B)]
        original=(self.t/'corners.jpg').read_bytes()
        for orientation,want in enumerate(expected,1):
            with self.subTest(orientation=orientation):
                tiff=b'II*\0'+struct.pack('<I',8)+struct.pack('<H',1)+struct.pack('<HHIHHI',0x112,3,1,orientation,0,0)
                app=b'Exif\0\0'+tiff
                data=original[:2]+b'\xff\xe1'+struct.pack('>H',len(app)+2)+app+original[2:]
                d=self.decode(data)
                xs=(272,752) if orientation<5 else (417,605)
                for (x,y),color in zip(((xs[0],150),(xs[1],150),(xs[0],450),(xs[1],450)),want):self.near(pixel(d,x,y),color)

    def test_png_rgb_alpha_palette_and_gray(self):
        images=[
            (png(1,1,8,2,[bytes([20,80,240])]),(20,80,240)),
            (png(1,1,8,6,[bytes([200,100,50,128])]),(100,50,25)),
            (png(1,1,8,0,[bytes([137])]),(137,137,137)),
            (png(1,1,1,0,[bytes([128])]),(255,255,255)),
            (png(1,1,16,0,[bytes([128,0])]),(128,128,128)),
            (png(1,1,8,3,[bytes([0])],chunk(b'PLTE',bytes([240,80,40]))+chunk(b'tRNS',bytes([128]))),(120,40,20)),
        ]
        for source,want in images:
            d=self.decode(source);self.near(pixel(d,512,300),want,1)

    def test_png_adam7(self):
        d=self.decode((self.t/'adam7.png').read_bytes())
        self.assertEqual(pixel(d,272,150),(255,0,0));self.assertEqual(pixel(d,752,450),(255,255,0))

    def test_ppm_exact_frame(self):
        original=HEADER+bytes([12,90,166])*(1024*600)
        self.assertEqual(self.decode(original),original)

    def test_invalid_images_preserve_existing_output(self):
        previous=HEADER+bytes([11,22,33])*(1024*600);self.out.write_bytes(previous)
        identity=self.out.stat()
        good=(self.t/'corners.png').read_bytes();badcrc=bytearray(good);badcrc[-1]^=1
        invalid=[b'',b'not an image', (self.t/'corners.jpg').read_bytes()[:-20],bytes(badcrc),good[:40],
                 b'P6\n9999 600\n255\n'+bytes(1024*600*3),HEADER+bytes(1024*600*3-1),previous+b'\0',
                 png(8193,1,8,2,[b'\0'*3]), png(4001,4000,8,2,[b'\0'*3])]
        for source in invalid:
            with self.subTest(length=len(source)):
                self.decode(source,ok=False)
                self.assertEqual(self.out.read_bytes(),previous)
                now=self.out.stat();self.assertEqual((now.st_ino,now.st_mtime_ns),(identity.st_ino,identity.st_mtime_ns))
        self.assertEqual(list(self.case.glob('frame.ppm.*')),[])

    def test_fifo_symlink_and_input_size_limits(self):
        source=self.case/'input'
        os.mkfifo(source)
        self.assertNotEqual(run([self.binary,'photo',source,self.out]).returncode,0)
        source.unlink();source.symlink_to(self.t/'corners.jpg')
        self.assertNotEqual(run([self.binary,'photo',source,self.out]).returncode,0)
        source.unlink()
        with source.open('wb') as f:f.truncate(32*1024*1024+1)
        self.assertNotEqual(run([self.binary,'photo',source,self.out]).returncode,0)
        self.assertFalse(self.out.exists())

    def worker(self, action, source=''):
        log=self.case/'run';(log/'slides').mkdir(parents=True,exist_ok=True)
        card=self.case/'card';card.mkdir(exist_ok=True)
        args=[shutil.which('sh'),self.helper,P/'media-worker.sh',log,self.binary,card,action,source]
        return args,log,card

    def test_worker_actual_decode_atomic_replacement_and_failure(self):
        good=self.case/'space and apostrophe\' $(false).PNG';good.write_bytes((self.t/'corners.png').read_bytes())
        args,log,_=self.worker('photo',good)
        result=run(args);self.assertEqual(result.returncode,0,result.stderr)
        frame=log/'slides/current.ppm';data=frame.read_bytes();identity=frame.stat()
        self.assertIn('FRAME=1 FORMAT=PNG LAST_ERROR=none',(log/'photo-state.txt').read_text())
        self.assertIn('Photo ready (PNG)',(log/'photo-status.txt').read_text())
        bad=self.case/'broken.JPG';bad.write_bytes(b'broken')
        args[-1]=bad;result=run(args);self.assertNotEqual(result.returncode,0)
        self.assertEqual(frame.read_bytes(),data)
        now=frame.stat();self.assertEqual((now.st_ino,now.st_mtime_ns),(identity.st_ino,identity.st_mtime_ns))
        self.assertIn('FAILED=1 FRAME=1',(log/'photo-state.txt').read_text())
        self.assertLessEqual((log/'photo-copy.txt').stat().st_size,4096)
        self.assertFalse((log/'slides/pending.ppm').exists())

    def test_cancelled_worker_does_not_replace_frame(self):
        args,log,_=self.worker('photo',self.t/'corners.png')
        frame=log/'slides/current.ppm';frame.write_bytes(HEADER+bytes(1024*600*3));identity=frame.stat()
        (log/'media-stop').touch();result=run(args)
        self.assertEqual(result.returncode,125,result.stderr)
        self.assertEqual(frame.stat().st_ino,identity.st_ino)
        self.assertEqual(frame.stat().st_mtime_ns,identity.st_mtime_ns)
        self.assertIn('LAST_ERROR=cancelled',(log/'photo-state.txt').read_text())

    def test_mp3_folders_case_spaces_limits_and_refresh(self):
        args,log,card=self.worker('scan')
        expected=[]
        for folder in ('','Music','TabletOS-audio','TabletOS-music'):
            directory=card/folder;directory.mkdir(exist_ok=True)
            f=directory/'track with space.Mp3';f.write_bytes(b'placeholder');expected.append(str(f))
        nested=card/'TabletOS-music'/'Album'/'Disc 1';nested.mkdir(parents=True)
        track=nested/'nested track.mp3';track.write_bytes(b'placeholder');expected.append(str(track))
        (card/'not-music.txt').write_text('x');(card/'linked.mp3').symlink_to(card/'track with space.Mp3')
        (card/'LinkedAlbum').symlink_to(nested,target_is_directory=True)
        result=run(args);self.assertEqual(result.returncode,0,result.stderr)
        self.assertEqual((log/'audio-list.txt').read_text().splitlines(),expected)
        for n in range(140):(card/f'{n:04}.mp3').touch()
        result=run(args);self.assertEqual(result.returncode,0)
        self.assertEqual(len((log/'audio-list.txt').read_text().splitlines()),128)
        for f in card.rglob('*.mp3'):f.unlink()
        (card/'track with space.Mp3').unlink()
        result=run(args);self.assertEqual(result.returncode,0)
        self.assertNotIn(str(card/'track with space.Mp3'),(log/'audio-list.txt').read_text())

    def test_mp3_decode_real_and_missing_pcm_reported_immediately(self):
        result=run([self.binary,'mp3-test',self.t/'silence.mp3'])
        self.assertEqual(result.returncode,0,result.stderr);self.assertIn('MP3 DECODE PASS',result.stdout)
        fixture=run([self.binary,'mp3-test',P/'media/test-tone.mp3'])
        self.assertEqual(fixture.returncode,0,fixture.stderr);self.assertIn('rate=44100 channels=1',fixture.stdout)
        args,log,card=self.worker('audio');shutil.copyfile(self.t/'silence.mp3',card/'test.mp3')
        proc=subprocess.Popen([str(x) for x in args],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
        try:
            until=time.monotonic()+10
            while time.monotonic()<until:
                if (log/'audio-state.txt').exists() and 'DECODE=pass PCM=missing' in (log/'audio-state.txt').read_text():break
                if proc.poll() is not None:break
                time.sleep(.025)
            self.assertIsNone(proc.poll())
            self.assertIn('DECODE=pass PCM=missing',(log/'audio-state.txt').read_text())
            self.assertEqual((log/'audio-status.txt').read_text().strip(),'MP3 ready / no ALSA output')
            self.assertFalse((log/'audio-play.txt').exists())
            (log/'media-stop').touch();stdout,stderr=proc.communicate(timeout=5)
            self.assertEqual(proc.returncode,0,(stdout,stderr))
        finally:
            if proc.poll() is None:proc.kill();proc.communicate()

    def test_slow_mp3_probe_does_not_delay_first_photo_or_survive_handover(self):
        args,log,card=self.worker('main')
        shutil.copyfile(self.t/'silence.mp3',card/'test.mp3')
        shutil.copyfile(self.t/'corners.png',card/'photo.png')
        wrapper=self.case/'slow-audio.sh';pidfile=self.case/'probe.pid'
        wrapper.write_text('#!'+shutil.which('sh')+'\ncase "$1" in\nmp3-test) '
            +'printf "%s\\n" "$$" > '+shlex.quote(str(pidfile))+'; exec '+shlex.quote(shutil.which('sleep'))+' 30;;\n'
            +'*) exec '+shlex.quote(str(self.binary))+' "$@";;\nesac\n')
        wrapper.chmod(0o755);args[4]=wrapper
        proc=subprocess.Popen([str(x) for x in args],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
        try:
            until=time.monotonic()+7
            while time.monotonic()<until and not (log/'slides/current.ppm').exists():time.sleep(.025)
            self.assertTrue((log/'slides/current.ppm').exists(),'A slow MP3 probe blocked the first photo')
            self.assertTrue(pidfile.exists())
            pid=int(pidfile.read_text());self.assertIn('WORKER=DECODING',(log/'audio-state.txt').read_text())
            (log/'media-stop').touch();stdout,stderr=proc.communicate(timeout=7)
            self.assertEqual(proc.returncode,0,(stdout,stderr))
            with self.assertRaises(ProcessLookupError):os.kill(pid,0)
            self.assertIn('WORKER=PAUSED',(log/'photo-state.txt').read_text())
            audio=(log/'audio-state.txt').read_text()
            self.assertIn('WORKER=PAUSED',audio)
            self.assertIn('DECODE=cancelled',audio)
            self.assertNotIn('failed',(log/'audio-status.txt').read_text())
        finally:
            if proc.poll() is None:
                (log/'media-stop').touch()
                try:proc.communicate(timeout=7)
                except subprocess.TimeoutExpired:proc.kill();proc.communicate()

    def test_real_ui_mode_and_photo_reader(self):
        result=run([self.ui,'--photo-mode-test']);self.assertEqual(result.returncode,0,result.stderr)
        source=self.decode((self.t/'corners.png').read_bytes())
        preview=self.case/'ui.ppm'
        result=run([self.ui,'--preview-photo',self.out,preview]);self.assertEqual(result.returncode,0,result.stderr)
        # The unoccluded top edge is the real decoded photo, not the gradient.
        self.near(pixel(preview.read_bytes(),800,10),(0,255,0),8)
        self.out.write_bytes(b'bad')
        self.assertNotEqual(run([self.ui,'--preview-photo',self.out,preview]).returncode,0)

    def test_photo_settings_render_retained_controls_and_diagnostics(self):
        result=run([self.ui,'--preview-photo-settings',self.out])
        self.assertEqual(result.returncode,0,result.stderr)
        data=self.out.read_bytes()
        background=pixel(data,1000,100)
        for x,y,w,h in ((32,92,300,52),(354,92,300,52),(32,158,300,52),
                        (354,158,300,52),(676,92,316,52),(676,158,316,52)):
            self.assertTrue(any(pixel(data,px,py)!=background
                                for py in range(y,y+h) for px in range(x,x+w)),
                            f'photo settings control at {(x,y)} was not rendered')
        for top,bottom in ((302,319),(319,336)):
            self.assertTrue(any(pixel(data,x,y)!=background for y in range(top,bottom) for x in range(32,992)),
                            f'photo diagnostics line at y={top} was not rendered')

    def test_ui_displays_runtime_version_from_diagnostic_file(self):
        source=self.case/'runtime-revision.txt'
        source.write_text('RUNTIME_REVISION=v32.9\n')
        result=run([self.ui,'--preview-version-test',source,self.out])
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertIn('RUNTIME_UI_VERSION=v32.9',result.stdout)

    def test_calendar_render_wraps_utf8_inside_panel(self):
        result=run([self.ui,'--preview-calendar-test',self.out])
        self.assertEqual(result.returncode,0,result.stderr)
        # The full-width calendar replaces the old Local Audio card. Three
        # larger 2x lines keep the event readable and bounded by the card.
        self.assertIn('CALENDAR_RENDER_LINES=3',result.stdout)
        data=self.out.read_bytes()
        self.assertTrue(data.startswith(HEADER))
        for line in range(3):
            ink=any(sum(pixel(data,x,y))>600
                    for y in range(382+line*34,416+line*34)
                    for x in range(64,958))
            self.assertTrue(ink,f'calendar line {line+1} was not rendered')
        self.assertFalse(any(sum(pixel(data,x,y))>550
                             for y in range(382,484)
                             for x in (*range(42,64),*range(958,978))),
                         'calendar text escaped its horizontal bounds')

    def test_wifi_pagination_and_network_address_refresh(self):
        result=run([self.ui,'--preview-wifi',self.out])
        self.assertEqual(result.returncode,0,result.stderr)
        data=self.out.read_bytes()
        background=pixel(data,1000,523)
        for y in range(521,527):
            self.assertTrue(all(pixel(data,x,y)==background for x in range(32,600)),
                            f'pagination overlaps footer at y={y}')
        for top,bottom,label in ((527,544,'panel URL'),(547,564,'PIN'),(570,588,'temporary profile notice')):
            self.assertTrue(any(pixel(data,x,y)!=background for y in range(top,bottom) for x in range(32,600)),
                            f'{label} was not rendered')
        connected=self.case/'net-connected.txt';disconnected=self.case/'net-disconnected.txt'
        connected.write_text('http://192.168.1.23:8080\nPIN 12345678 (login nano)\n')
        disconnected.write_text('Network settings: waiting for Wi-Fi\n')
        result=run([self.ui,'--wifi-address-test',connected,disconnected])
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertEqual(result.stdout,'Network settings: waiting for Wi-Fi\n\n')

    def test_weather_labels_icons_and_states(self):
        state=self.case/'weather.txt'
        state.write_text(f'STATE=OK TEMP=12.3 CODE=95 UPDATED={int(time.time())}\n')
        result=run([self.ui,'--preview-weather-test',state,self.out])
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertIn('WEATHER_LABEL=12.3°C Burza',result.stdout)
        data=self.out.read_bytes()
        self.assertTrue(any(sum(pixel(data,x,y))>450 for y in range(180,206) for x in range(610,638)),
                        'weather icon was not rendered')
        self.assertTrue(any(sum(pixel(data,x,y))>600 for y in range(174,208) for x in range(650,900)),
                        'large temperature was not rendered')
        state.write_text('STATE=NO_LOCATION\n')
        result=run([self.ui,'--preview-weather-test',state,self.out])
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertIn('WEATHER_LABEL=Set location for weather',result.stdout)
        state.write_text('STATE=OFFLINE\n')
        result=run([self.ui,'--preview-weather-test',state,self.out])
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertIn('WEATHER_LABEL=Weather offline',result.stdout)
        state.write_text(f'STATE=STALE TEMP=12.3 CODE=3 UPDATED={int(time.time())}\n')
        result=run([self.ui,'--preview-weather-test',state,self.out])
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertIn('WEATHER_LABEL=12.3°C STALE',result.stdout)
        result=run([self.ui,'--weather-codes-test'])
        self.assertEqual(result.returncode,0,result.stderr)

    def test_real_ui_reports_frame_visibility_and_reason(self):
        state=self.case/'photo-display.txt'
        for mode,expected in (
            ('night','MODE=AUTO NIGHT=1 FRAME=1 FULLSCREEN=0 VISIBLE=0 REASON=night'),
            ('day','MODE=AUTO NIGHT=0 FRAME=1 FULLSCREEN=0 VISIBLE=1 REASON=background'),
            ('fullscreen','MODE=AUTO NIGHT=0 FRAME=1 FULLSCREEN=1 VISIBLE=1 REASON=fullscreen'),
            ('empty','MODE=AUTO NIGHT=1 FRAME=0 FULLSCREEN=0 VISIBLE=0 REASON=no-frame'),
            ('settings','MODE=AUTO NIGHT=1 FRAME=1 FULLSCREEN=0 VISIBLE=0 REASON=other-screen'),
            ('music','MODE=AUTO NIGHT=1 FRAME=1 FULLSCREEN=0 VISIBLE=0 REASON=other-screen'),
        ):
            result=run([self.ui,'--photo-display-test',state,mode]);self.assertEqual(result.returncode,0,result.stderr)
            self.assertEqual(state.read_text().strip(),expected)
            self.assertFalse(state.with_suffix('.txt.tmp').exists())


if __name__ == '__main__':
    unittest.main(verbosity=2)
