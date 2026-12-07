"""The fake interfaces behave as the simulator relies on."""

import pytest

from harness.fakes.interfaces import (
    FakeClock, FakeFolder, FakePrivateStorage, FakeRandom, FolderError)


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
    a.copy_to("a.log", b)
    assert b.size("a.log") == 8
    b.damage("a.log", 0, ord("X"))
    assert b.read("a.log", 0, 3) == b"Xne"
    b.remove("a.log")
    assert b.list() == []
