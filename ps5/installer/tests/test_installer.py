"""The installer without a PS5, WSL or a window: python -m unittest discover ps5/installer/tests"""
import io
import json
import struct
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent), str(HERE)]
import app  # noqa: E402
import builder  # noqa: E402
import console  # noqa: E402
import machine  # noqa: E402
from console import Cancelled, Console, Problem, ShadowMount  # noqa: E402
from fake_ps5 import FakePs5  # noqa: E402

PKG = bytes(range(256)) * 12000         # 3 MB
RECORD = {"version": "2.1.0", "game": "1.9.0", "size": len(PKG), "sha256": "ab" * 32}


def quiet(*_a):
    pass


class WithPs5(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.ps5 = FakePs5(Path(self.dir.name))
        self.console = Console("127.0.0.1", self.ps5.ftp_port, api=ShadowMount("127.0.0.1", self.ps5.api_port), sleep=quiet)
        self.home = Path(self.dir.name) / "data/homebrew"
        self.cancel = threading.Event()

    def tearDown(self):
        self.ps5.close()
        self.dir.cleanup()

    def test_a_new_ps5(self):
        s = self.console.status()
        self.assertEqual((s.homebrew, s.shadowmount, s.package, s.game, s.registered), (True, "1.7", None, None, False))
        self.assertEqual(s.installed_text(), "Not installed yet")
        self.assertEqual(s.free, 300 << 30)
        seen = []
        self.assertTrue(self.console.send_game(io.BytesIO(PKG), "Mario Kart World [x].nup", len(PKG), lambda d, t: seen.append(d), self.cancel))
        self.assertEqual((self.home / "PPSA99180/mkwmp/Mario Kart World [x].nup").read_bytes(), PKG)
        self.assertEqual(seen[-1], len(PKG))
        self.console.send_package(io.BytesIO(PKG), RECORD, quiet, quiet, self.cancel)
        self.assertEqual(self.ps5.package.read_bytes(), PKG)
        self.assertTrue(self.console.register(self.cancel))
        s = self.console.status()
        self.assertEqual((s.package, s.registered, s.game.size), (len(PKG), True, len(PKG)))
        self.assertEqual(s.installed_text(), "Installed: version 2.1.0, for game 1.9.0")
        self.assertEqual(sorted(p.name for p in self.home.iterdir()), ["PPSA99180", "PPSA99180.ffpkg"])    # nothing left over
        # the same game again: not sent
        self.assertFalse(self.console.send_game(io.BytesIO(PKG), "other name.nup", len(PKG), quiet, self.cancel))

    def test_a_broken_connection_goes_on_where_it_stopped(self):
        self.ps5.cut_after = 1 << 20
        starts = []
        real = console.Ftp.send

        def send(ftp, src, path, offset, *a):
            starts.append(offset)
            return real(ftp, src, path, offset, *a)
        console.Ftp.send = send
        try:
            self.console.send_game(io.BytesIO(PKG), "g.nup", len(PKG), quiet, self.cancel)
        finally:
            console.Ftp.send = real
        self.assertEqual((self.home / "PPSA99180/mkwmp/g.nup").read_bytes(), PKG)
        self.assertEqual(starts[0], 0)
        self.assertGreaterEqual(starts[1], 1 << 20)

    def test_the_game_from_the_ps5(self):
        (self.home / "PPSA99180/mkwmp").mkdir(parents=True)
        (self.home / "PPSA99180/mkwmp/MKW: mine.nup".replace(":", "")).write_bytes(PKG)
        self.ps5.cut_after = 1 << 20
        game = self.console.status().game
        self.ps5.cut_after = 1 << 20
        to = Path(self.dir.name) / "pc"

        class Quick(threading.Event):
            def wait(self, timeout=None):
                return super().wait(0)
        got = self.console.fetch_game(game, to, quiet, Quick())
        self.assertEqual(got.read_bytes(), PKG)
        self.assertEqual([p.name for p in to.iterdir()], ["MKW mine.nup"])
        self.assertEqual(self.console.fetch_game(game, to, self.fail, Quick()), got)    # there already: nothing is copied

    def test_it_waits_for_the_game_to_be_closed(self):
        self.ps5.package.write_bytes(b"old")
        self.ps5.running = 2
        said = []

        class Quick(threading.Event):
            def wait(self, timeout=None):
                return super().wait(0)

        def say(t):
            said.append(t)
            self.assertEqual(self.ps5.package.read_bytes(), b"old")     # not touched while it runs
        self.console.send_package(io.BytesIO(PKG), RECORD, quiet, say, Quick())
        self.assertIn("Close it there", said[0])
        self.assertEqual(said[-1], "")
        self.assertEqual(self.ps5.package.read_bytes(), PKG)

    def test_another_game_file_is_kept_aside(self):
        usb = Path(self.dir.name) / "mnt/usb0/mkwmp"        # the title would read this one before /data's
        usb.mkdir(parents=True)
        (usb / "old.nup").write_bytes(b"1.8.0")
        notes = []
        self.assertTrue(self.console.send_game(io.BytesIO(PKG), "new.nup", len(PKG), quiet, self.cancel, notes.append))
        self.assertEqual([p.name for p in usb.iterdir()], ["old.nup.old"])
        self.assertEqual((usb / "old.nup.old").read_bytes(), b"1.8.0")
        self.assertEqual(self.console.status().game.path, "/data/homebrew/PPSA99180/mkwmp/new.nup")
        self.assertIn("/mnt/usb0/mkwmp/old.nup.old", notes[0])

    def test_saves_and_a_folder_install(self):
        t = self.home / "PPSA99180"
        (t / "mkwmp/profile").mkdir(parents=True)
        (t / "mkwmp/profile/save").write_bytes(b"mine")
        (t / "eboot.bin").write_bytes(b"x")
        (t / "sce_sys").mkdir()
        self.assertTrue(self.console.status().folder_install)
        self.console.send_package(io.BytesIO(PKG), RECORD, quiet, quiet, self.cancel)
        self.assertEqual((t / "mkwmp/profile/save").read_bytes(), b"mine")
        self.assertFalse((t / "eboot.bin").exists())
        self.assertEqual(sorted(p.name for p in next(t.glob("older-install-*")).iterdir()), ["eboot.bin", "sce_sys"])

    def test_an_update_leaves_the_game_alone(self):
        """Page 2 skipped: nothing is sent but the package, and the build reads the same game on this PC, copied from the PS5
        when this PC has none or another one."""
        game = self.home / "PPSA99180/mkwmp/mine.nup"
        game.parent.mkdir(parents=True)
        game.write_bytes(PKG)
        self.ps5.package.write_bytes(b"old")
        pc = Path(self.dir.name) / "pc"
        (pc / "game").mkdir(parents=True)
        same, other = pc / "same.nup", pc / "other.nup"
        same.write_bytes(PKG)
        other.write_bytes(b"1.8.0")
        made = pc / "made.ffpkg"
        made.write_bytes(PKG)
        built = []

        class Built:
            def __init__(self, _log):
                pass

            def prepare(self, *_a):
                pass

            def build(self, nup, *_a):
                built.append(Path(nup).read_bytes())
                return made, RECORD
        for here, copied in ((str(same), False), ("", True), (str(other), True)):
            a = app.App.__new__(app.App)
            a.console, a.status, a.cancel, a.update, a.notes, a.settings = self.console, self.console.status(), threading.Event(), True, [], {"game": here}
            a.rows, a.log = mock.MagicMock(), quiet
            a.ui = lambda fn, *args: fn(*args)
            a.remember = lambda **kw: a.settings.update(kw)
            with mock.patch.object(builder, "Builder", Built), mock.patch.object(builder, "game_version", return_value="1.9.0"), \
                    mock.patch.object(machine, "HOME", pc), mock.patch.object(self.console, "send_game", self.fail):
                self.assertTrue(a.install_all(here))
            self.assertEqual(built.pop(), PKG)
            self.assertEqual(a.settings["game"], str(pc / "game/mine.nup") if copied else here)
            self.assertEqual((pc / "game/mine.nup").exists(), copied)
            (pc / "game/mine.nup").unlink(missing_ok=True)
            self.assertEqual(sorted(p.name for p in game.parent.iterdir()), ["installer.json", "mine.nup"])
            self.assertEqual(self.ps5.package.read_bytes(), PKG)

    def test_only_its_own_unfinished_copies_go(self):
        for n in ("PPSA99180.0123456789ab.part", "PPSA99180.0123456789ab", "PPSA11111.ffpkg", "PPSA99180.notes"):
            (self.home / n).write_bytes(b"x")
        self.console.send_package(io.BytesIO(PKG), RECORD, quiet, quiet, self.cancel)
        self.assertEqual(sorted(p.name for p in self.home.iterdir()), ["PPSA11111.ffpkg", "PPSA99180", "PPSA99180.ffpkg", "PPSA99180.notes"])

    def test_stopping(self):
        self.cancel.set()
        with self.assertRaises(Cancelled):
            self.console.send_game(io.BytesIO(PKG), "g.nup", len(PKG), quiet, self.cancel)
        self.assertFalse((self.home / "PPSA99180/mkwmp/g.nup").exists())

    def test_without_shadowmount(self):
        self.ps5.api_on = False
        s = self.console.status()
        self.assertEqual((s.shadowmount, s.shadowmount_seen), (None, True))
        self.console.send_package(io.BytesIO(PKG), RECORD, quiet, quiet, self.cancel)
        self.assertFalse(self.console.register(self.cancel))

    def test_a_package_from_elsewhere_has_no_version(self):
        self.console.send_package(io.BytesIO(PKG), RECORD, quiet, quiet, self.cancel)
        self.ps5.package.write_bytes(b"by hand")
        self.assertEqual(self.console.status().installed_text(), "Installed")


class Addresses(unittest.TestCase):
    def test_addresses(self):
        self.assertEqual(console.parse_address(" 192.168.1.20 "), ("192.168.1.20", None))
        self.assertEqual(console.parse_address("ftp://192.168.1.20:1337/"), ("192.168.1.20", 1337))
        for bad in ("", "192.168.1", "192.168.1.", "192.168.1.300", "my ps5", "192.168.1.20:99999"):
            with self.assertRaises(Problem, msg=bad):
                console.parse_address(bad)

    def test_nobody_there(self):
        with self.assertRaises(Problem) as e:
            Console.find("127.0.0.1:9")
        self.assertIn("Nothing answers", str(e.exception))


class Game(unittest.TestCase):
    def nup(self, main: bytes, magic=b"NUP\x01") -> str:
        """A .nup with exefs/main alone (the layout of ps5/port/tools/prepare/nup.py)."""
        pool = b"exefsromfsmain"
        dirs = [(0, 0, 0, 2), (0, 5, 2, 1), (5, 5, 3, 0)]       # name offset, length, first child, children
        pool_at = 0x30 + 0x40 + 3 * 24 + 80 + 3 * 4
        toc = struct.pack("<4sIQQQQ", b"TOC\x01", 1, 3, 1, pool_at, len(pool)).ljust(0x30, b"\0")
        toc += struct.pack("<QIIII", 0x0400C3F00006E000, 0, 1, 2, 0).ljust(0x40, b"\0")
        toc += b"".join(struct.pack("<4I8x", *d) for d in dirs)
        toc += (struct.pack("<IIQQQ", 10, 4, len(main), 4096, len(main))).ljust(80, b"\0")
        toc += struct.pack("<3I", 1, 2, 3) + pool
        f = tempfile.NamedTemporaryFile(suffix=".nup", delete=False)
        f.write((magic + struct.pack("<II", 0x10080, 0x80)).ljust(0x80, b"\0") + toc)
        f.seek(4096)
        f.write(main)
        f.close()
        self.addCleanup(Path(f.name).unlink)
        return f.name

    def main(self, build_id: str) -> bytes:
        return b"NSO0".ljust(0x40, b"\0") + bytes.fromhex(build_id) + bytes(64)

    def test_versions(self):
        self.assertEqual(builder.game_version(self.nup(self.main("f5d2aabbe31e639e"))), "1.9.0")
        self.assertEqual(builder.game_version(self.nup(self.main("d00e4f399e411d06"))), "1.8.0")
        for main, says in ((self.main("9e244438c3d8ef1c"), "Update your copy"), (self.main("00" * 8), "not Mario Kart World 1.8.0 or 1.9.0")):
            with self.assertRaises(Problem) as e:
                builder.game_version(self.nup(main))
            self.assertIn(says, str(e.exception))
        with self.assertRaises(Problem):
            builder.game_version(self.nup(b"", magic=b"PK\3\4"))

    def test_paths(self):
        self.assertEqual(machine.Wsl.game_path(r"D:\My Games\a [x].nup"), "/mnt/d/My Games/a [x].nup")
        with self.assertRaises(Problem):
            machine.Wsl.game_path(r"\\nas\games\a.nup")

    def test_a_game_named_at_the_start(self):
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(app.given_game([d]), "")
            one = Path(d) / "Mario Kart World.NUP"
            one.touch()
            self.assertEqual(app.given_game(["--x", d]), str(one))
            self.assertEqual(app.given_game([str(one)]), str(one))
            (Path(d) / "other.nup").touch()
            self.assertEqual(app.given_game([d]), "")       # which one? the player chooses

    @unittest.skipIf(machine.WINDOWS, "a Linux PC's")
    def test_the_folder_linux(self):
        """Its commands run as root in the folder, see the game file and end when told to, with namespaces and with proot."""
        import shutil
        import subprocess
        import time
        with tempfile.TemporaryDirectory() as d:
            game = Path(d) / "my game [x].nup"
            game.write_bytes(b"NUP")
            for proot in (False, True):
                if proot and not (shutil.which("proot") or (machine.HERE / "proot").is_file()):
                    continue
                box = machine.Folder(Path(d) / str(proot), proot)
                for n in ("dev", "proc", "etc", "root", "usr/bin", "usr/lib", "work/out", "tc"):
                    (box.root / n).mkdir(parents=True)
                (box.root / "tc/IMAGE").write_text("7\n")
                busybox = shutil.which("busybox")
                if not busybox:
                    self.skipTest("no busybox to put in it")
                for n in ("env", "sh", "cat", "id", "sleep"):
                    shutil.copy(busybox, box.root / "usr/bin" / n)
                (box.root / "bin").symlink_to("usr/bin")
                self.assertEqual(box.image(), 7)
                rc, out = machine.run(box.command("sh", "-c", "id -u; cat \"$1\"; echo x > /work/out/x", "sh", box.game_path(str(game)), game=str(game)))
                self.assertEqual((rc, out), (0, "0\nNUP"), proot)
                self.assertEqual((box.out / "x").read_text(), "x\n")
                p = subprocess.Popen(box.command("sh", "-c", "sleep 0.7; sleep 0.7; sleep 0.7; echo late > /work/out/late"), stdin=subprocess.DEVNULL, **machine.OWN)
                time.sleep(0.7)
                at = time.monotonic()
                box.stop(p)
                self.assertLess(time.monotonic() - at, 3)
                time.sleep(2.5)
                self.assertFalse((box.out / "late").exists(), f"it went on, proot {proot}")
                box.remove()
                self.assertEqual(box.image(), 0)

    def test_the_steps_are_build_shs(self):
        sh = (HERE.parent.parent / "build/build.sh").read_text(encoding="utf-8")
        at = -1
        for name, _, _ in builder.STEPS:
            now = sh.find(f'echo "==> {name}"' if name == "sync" else f"step {name} ", at + 1)
            self.assertGreater(now, at, name)
            at = now

    def test_an_update_compiles_what_changed(self):
        """make.py dates every source file 1970: a sync that keeps that date hides a changed file from ninja."""
        sh = (HERE.parent.parent / "build/build.sh").read_text(encoding="utf-8")
        self.assertIn("SYNC=(rsync -a --checksum --no-times --delete)", sh)
        self.assertNotIn("\nrsync ", sh)

    def test_tools(self):
        t = json.loads((HERE.parent / "tools.json").read_text(encoding="utf-8"))
        image = (HERE.parent / "image/make_image.sh").read_text(encoding="utf-8")
        self.assertIn(f"\nIMAGE={t['image']}\n", image.replace("\r", ""))
        self.assertTrue(t["url"].endswith(f"-tools-{t['image']}.tar.gz") and len(t["sha256"]) == 64)


if __name__ == "__main__":
    unittest.main()