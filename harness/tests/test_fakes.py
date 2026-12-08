"""The fake interfaces behave as the simulator relies on."""

import pytest

from harness.fakes.interfaces import (
    CacheError, Died, FakeClock, FakeDisk, FakeFolder, FakePrivateStorage,
    FakeRandom, FolderError)


def test_clock_advances_jumps_and_gives_local_day():
    clock = FakeClock(now_ms=86_400_000 - 60_000, utc_offset_min=0)
    assert clock.local_day() == 0
    clock.advance(60_000)
    assert clock.local_day() == 1
    clock.jump_to(0)
    assert clock.now() == 0
    clock.utc_offset_min = -1
    assert clock.local_day() == -1
    with pytest.raises(ValueError):
        clock.advance(-1)


def test_random_repeats_from_seed_and_can_be_forced():
    assert FakeRandom(7).bytes(8) == FakeRandom(7).bytes(8)
    assert FakeRandom(7).bytes(8) != FakeRandom(8).bytes(8)
    rng = FakeRandom(7)
    rng.force(b"\x01" * 8)
    assert rng.bytes(8) == b"\x01" * 8
    assert rng.bytes(8) == FakeRandom(7).bytes(8)


def test_private_storage_and_lock():
    store = FakePrivateStorage()
    assert store.get("id") is None
    store.put("id", b"abc")
    assert store.get("id") == b"abc"
    assert store.take_lock() is True
    assert store.take_lock() is False
    store.release_lock()
    assert store.take_lock() is True


def test_folder_append_read_list():
    folder = FakeFolder()
    folder.create("a.log")
    folder.append("a.log", b"hello\n")
    folder.flush("a.log")
    assert folder.list() == ["a.log"]
    assert folder.size("a.log") == 6
    assert folder.read("a.log", 2, 3) == b"llo"
    assert folder.read("a.log", 6, 10) == b""


def test_folder_faults():
    folder = FakeFolder()
    folder.create("a.log")

    folder.fail_append = 1
    with pytest.raises(FolderError):
        folder.append("a.log", b"x\n")
    assert folder.size("a.log") == 0

    folder.tear_append = 1
    with pytest.raises(FolderError):
        folder.append("a.log", b"xy\n")
    assert folder.read("a.log", 0, 9) == b"x"

    folder.fail_flush = 1
    with pytest.raises(FolderError):
        folder.flush("a.log")
    folder.flush("a.log")

    folder.unreadable.add("a.log")
    with pytest.raises(FolderError):
        folder.read("a.log", 0, 1)
    folder.unreadable.clear()

    folder.read_only = True
    assert folder.can_write() is False
    with pytest.raises(FolderError):
        folder.append("a.log", b"z")
    folder.read_only = False

    folder.available = False
    with pytest.raises(FolderError):
        folder.list()


def test_folder_sync_side():
    a, b = FakeFolder(), FakeFolder()
    a.create("a.log")
    a.append("a.log", b"one\ntwo\n")
    b.deliver("a.log", a.read("a.log", 0, 4))
    assert b.read("a.log", 0, 99) == b"one\n"
    b.deliver("a.log", a.read("a.log", 0, 8))
    assert b.size("a.log") == 8
    assert not hasattr(b, "copy_to")    # HARNESS.md layer 1: no copy call
    b.unreadable_from["a.log"] = 4      # the first line can be read
    assert b.read("a.log", 0, 4) == b"one\n"
    for offset, length in ((0, 5), (4, 1), (7, 1)):
        with pytest.raises(FolderError):
            b.read("a.log", offset, length)
    b.unreadable_from.clear()
    b.damage("a.log", 0, ord("X"))
    assert b.read("a.log", 0, 3) == b"Xne"
    b.remove("a.log")
    assert b.list() == []


def test_private_storage_cache_and_its_faults():
    store = FakePrivateStorage()
    assert store.open_cache() is None and store.default_folder == "/private/logs"
    store.cache = cache = object()
    assert store.open_cache() is cache
    store.cache_unreadable = True
    with pytest.raises(CacheError):
        store.open_cache()
    store.delete_cache()
    assert store.open_cache() is None           # deleting it clears the fault

    store.commit_cache()                        # no fault: nothing happens
    store.fail_cache, store.fail_cache_after = 2, 1
    store.commit_cache()                        # one more still succeeds
    for _ in range(2):
        with pytest.raises(CacheError):
            store.commit_cache()
    store.commit_cache()
    assert (store.fail_cache, store.fail_cache_after) == (0, 0)


def test_folder_file_that_cannot_be_opened():
    folder = FakeFolder()
    folder.create("a.log")
    folder.append("a.log", b"x\n")
    folder.create("b.log")
    folder.unopenable.add("a.log")
    assert folder.list() == ["a.log", "b.log"]
    for call in (lambda: folder.create("a.log"), lambda: folder.size("a.log"),
                 lambda: folder.read("a.log", 0, 1), lambda: folder.append("a.log", b"y"),
                 lambda: folder.flush("a.log")):
        with pytest.raises(FolderError):
            call()
    folder.append("b.log", b"y\n")              # other files are not touched
    folder.unopenable.clear()
    assert folder.read("a.log", 0, 9) == b"x\n"


def test_folder_short_write_and_the_app_dying():
    folder = FakeFolder()
    folder.create("a.log")
    # A short write: the call fails after some bytes; the app lives on.
    folder.tear_append = 2
    with pytest.raises(FolderError):
        folder.append("a.log", b"abc\n")
    assert folder.read("a.log", 0, 9) == b"ab" and folder.tear_append is None
    # The app dies during an append.  Died is not a FolderError, so no
    # code that handles a failed call can go on after it.
    assert not issubclass(Died, FolderError)
    folder.die_in_append = 1
    with pytest.raises(Died):
        folder.append("a.log", b"cde\n")
    assert folder.read("a.log", 0, 9) == b"abc"
    folder.die_in_append = -1                   # all but the last byte
    with pytest.raises(Died):
        folder.append("a.log", b"de\n")
    assert folder.read("a.log", 0, 9) == b"abcde"
    folder.die_in_append = 0                    # before anything is written
    with pytest.raises(Died):
        folder.append("a.log", b"f\n")
    assert folder.read("a.log", 0, 9) == b"abcde" and folder.die_in_append is None
    # The app dies after a flush that succeeded.
    folder.append("a.log", b"\n")
    folder.die_after_flush = True
    with pytest.raises(Died):
        folder.flush("a.log")
    assert folder.flushed["a.log"] == 6 and folder.die_after_flush is False
    folder.flush("a.log")


def test_the_power_goes_off(new_folder=FakeFolder):
    # covers: 1.8, 1.12
    # What the app appended and did not flush is lost; what was flushed,
    # and what the sync tool wrote, stays.
    folder = new_folder()
    folder.create("a.log")
    folder.append("a.log", b"one\n")
    folder.flush("a.log")
    folder.append("a.log", b"two\n")
    assert folder.not_flushed() == {"a.log": b"two\n"}
    folder.tear_append = 2
    with pytest.raises(FolderError):
        folder.append("a.log", b"three\n")
    assert folder.not_flushed() == {}           # the app was told it failed
    folder.deliver("b.log", b"synced\n")
    assert folder.read("a.log", 0, 99) == b"one\ntwo\nth"
    folder.power_cut()
    assert folder.read("a.log", 0, 99) == b"one\n"
    assert folder.read("b.log", 0, 99) == b"synced\n"
    folder.append("a.log", b"four\n")
    folder.flush("a.log")
    folder.append("a.log", b"five\n")
    assert folder.not_flushed() == {"a.log": b"five\n"}
    folder.power_cut()
    assert folder.read("a.log", 0, 99) == b"one\nfour\n"
    folder.power_cut()                          # nothing more to lose
    assert folder.read("a.log", 0, 99) == b"one\nfour\n"


class PowerCutLosesNothing(FakeFolder):
    def power_cut(self):
        pass


class FlushedBytesAreLostToo(FakeFolder):
    def flush(self, name):
        kept = self.unflushed.get(name)
        super().flush(name)
        if kept is not None:
            self.unflushed[name] = kept


PLANTED = [PowerCutLosesNothing, FlushedBytesAreLostToo]


@pytest.mark.parametrize("planted", PLANTED, ids=[p.__name__ for p in PLANTED])
def test_planted_fake_bugs_are_caught(planted):
    # covers: 1.8
    with pytest.raises(AssertionError):
        test_the_power_goes_off(planted)


def test_folder_log_replaced_by_a_different_one_of_the_same_name():
    folder = FakeFolder()
    folder.deliver("a.log", b"one\ntwo\n")
    folder.deliver("a.log", b"three\n")
    assert folder.read("a.log", 0, 99) == b"three\n"
    folder.remove("a.log")
    assert folder.list() == []
    folder.deliver("a.log", b"one\n")            # it comes back, shorter
    assert folder.size("a.log") == 4


def test_disk():
    disk = FakeDisk()
    assert not disk.exists("/a")
    with pytest.raises(FolderError):
        disk.folder("/a")
    disk.create("/a")
    folder = disk.folder("/a")
    folder.create("x.log")
    disk.create("/a")                           # it exists: nothing changes
    assert disk.folder("/a") is folder and disk.exists("/a")
    disk.fail_create = True
    with pytest.raises(FolderError):
        disk.create("/b")
    assert not disk.exists("/b")
