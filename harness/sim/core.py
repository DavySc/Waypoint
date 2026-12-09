"""The simulator's Host and Install for the C core (HARNESS.md layer 4,
docs/PLAN.md H15), through its shared library (H12, WAYPOINT_CORE_LIB).

As long as the core has only the store (M2), run it with the run kinds
"store", "store-rough" and "store-shared": their only user action is
Install.edit (wp_test_edit), and they ask nothing of sections 3-8.  The
calls of the other kinds raise AttributeError until the core has them.
"""

from harness.compare.core_adapter import Core, cache_file, read_cache_file
from harness.sim.adapter import Host, Install


class CoreHost(Host):
    def __init__(self, library_path):
        self.library_path = library_path

    def start(self, clock, rng, private, disk):
        core = Core(self.library_path)
        core.start(clock, rng, private, disk)
        return CoreInstall(core, private)

    def _peek(self, private):
        return read_cache_file(self.library_path, cache_file(private))

    def cache_token(self, private):
        """The generation of the cache file (1.9: a new one for every
        cache made), as an object that stays the same while it does."""
        found = self._peek(private)
        if found is None:
            return None
        generation = found[0]
        token = getattr(private, "core_cache_token", None)
        if token is None or token[0] != generation:
            token = (generation, object())
            private.core_cache_token = token
        return token[1]

    def positions(self, private):
        found = self._peek(private)
        return None if found is None else dict(found[1])


class CoreInstall(Install):
    def __init__(self, core, private):
        self.core = core
        self.private = private

    @property
    def exit(self):
        exit = self.core.exit
        return None if exit == "died" else exit

    def read_pass(self):
        self.core.read_pass()

    def thirty_seconds(self):
        self.core.thirty_seconds_passed()

    def time_passed(self):
        # M2 has no wp_time_passed; section 1 needs none (a store does
        # nothing when only time passes).
        try:
            self.core.lib.wp_time_passed
        except AttributeError:
            return
        self.core.time_passed()

    def change_folder(self, path):
        # WO-3.12 (0.1, 10.2): the control of "Change" is shown in Settings only.  (A core
        # of M2 has no views: its change_folder works in any.)
        try:
            self.core.lib.wp_show_view
        except AttributeError:
            pass
        else:
            self.core.press("show_view", "settings")
        self.core.press("change_folder", path)
        return self.core.exit

    def edit(self, writes):
        return self.core.edit(writes)

    def install_id(self):
        return (self.private.get(Core.INSTALL_ID_KEY) or b"").decode("ascii")

    def entries(self):
        return {key: ((l, c, d), value)
                for key, (l, c, d, value) in self.core.each_entry().items()}

    def newest_lc(self):
        return self.core.newest_lc()

    def unavailable(self):
        return self.core.store_shown()[0]
