"""Bugs of the reference that the simulator found, each as a fixed case."""

from harness.reference.storage import App
from harness.tests.storage_kit import TASK, Device


def test_choosing_the_folder_in_use_does_nothing():
    # covers: 3.10
    # Step 1: "If F is the folder in use, stop: nothing is done."  The
    # reference went on to step 3: it forgot every pos and restarted, and
    # the restart emptied the undo slots (7.4).
    d = Device()
    app = d.start()
    app.set_length(TASK, 30)
    assert app.undo_offered(TASK, "len")
    positions = dict(d.private.cache.logs)
    files = {name: bytes(data) for name, data in d.folder.files.items()}
    assert app.change_folder(app.folder_path) is None
    assert app.exit is None and not app.unavailable
    assert d.private.cache.logs == positions and positions[app.own][0] > 0
    assert {name: bytes(data) for name, data in d.folder.files.items()} == files
    assert app.undo_offered(TASK, "len")
    # Also when the folder cannot be listed or written at the moment.
    d.folder.available = False
    assert app.change_folder(app.folder_path) is None and app.exit is None
    d.folder.available = True
    d.folder.read_only = True
    assert app.change_folder(app.folder_path) is None and app.exit is None
    assert isinstance(app, App)
