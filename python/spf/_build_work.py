"""What the assistant has built: numbers of things and steps, kept until the work is dropped.

A step remembers how everything it touched was before it, so it can be taken back as a whole, also
after a restart. Krypton holds the things themselves.
"""

from __future__ import annotations

import contextlib
import math
from collections.abc import Iterable, Iterator, Sequence
from typing import Any

from spf import _build_clear as clearing
from spf import _build_extras as extras
from spf import _krypton as krypton
from spf._player_view import until
from spf.actor_ai import get_ref_details
from spf.api import get_player
from spf.storage import get_global_storage
from spf.tasks import sleep
from spf.types import Vec3

Thing = dict[str, Any]  # form, name, pos, yaw (degrees), scale, light, sound, vfx, id
_FIELDS = ("form", "pos", "yaw", "scale", *extras.KINDS)


class Work:
    def __init__(self) -> None:
        self.note = ""  # what the last change leaves for later
        self._store = get_global_storage("spf_build")
        self.data: dict[str, Any] = self._store.get("work") or self._empty()

    @staticmethod
    def _empty() -> dict[str, Any]:
        names = {"project": "", "mod": "", "saved": False, "next": 1}
        return {**names, "things": {}, "steps": [], "views": []}

    def save(self) -> None:
        self._store.set("work", self.data)
        self._store.save_global()

    def clear(self) -> None:
        self.data = self._empty()
        self.save()

    # -- Projects ------------------------------------------------------------------------------

    @property
    def project(self) -> str:
        return str(self.data["project"])

    def ours(self) -> list[str]:
        return list(self._store.get("projects") or [])

    def works(self) -> dict[str, dict[str, Any]]:
        """Finished works that can be opened again."""
        return dict(self._store.get("works") or {})

    def _shelve(self, name: str) -> None:
        self._store.set("works", {n: data for n, data in self.works().items() if n != name})
        self.save()

    def next_view(self) -> str:
        """A name for a picture; the oldest are written over."""
        number = int(self._store.get("shots") or 0) + 1
        self._store.set("shots", number)
        return f"build_before_{number % 24}"

    def begin(self, name: str) -> None:
        """Take a project for this work. One that was not made here belongs to the player."""
        if self.project and name and name.casefold() != self.project.casefold():
            if not self.data["saved"] and (self.things or self.hidden):
                raise ValueError(
                    f"the work {self.project!r} is not saved: keep, mod or drop it first "
                    "(spf_build_done), or go on without `project`"
                )
            self._store.set("works", {**self.works(), self.project: self.data})
            self.clear()
        if self.project:
            return
        self.sweep()
        for known, data in self.works().items():
            if known.casefold() == name.casefold():
                self.data = data
                self._shelve(known)
                self.check()
                return
        name = name or "SPF_Build"
        taken = [p["name"].casefold() for p in krypton.order("project")["projects"]]
        if name.casefold() in taken and not self._is_empty(name):
            raise ValueError(
                f"there is a project {name!r} already, and it is finished or the player's: "
                "give another `project` name"
            )
        self.data["project"] = name
        self.save()

    def _is_empty(self, name: str) -> bool:
        """A project from here with nothing in it: it can be taken up again, and dropped."""
        if name not in self.ours():
            return False
        known = next(p for p in krypton.order("project")["projects"] if p["name"] == name)
        return not any(known.get(key) for key in ("objects", "changes", "rules"))

    def knows(self, name: str) -> bool:
        """Whether there is a work of this name that can be opened."""
        names = [self.project, *self.works(), *self.ours()]
        return name.casefold() in [known.casefold() for known in names if known]

    @property
    def kept(self) -> bool:
        """Whether it has been saved as a project or a mod at some time."""
        return bool(self.data["saved"] or self.data["mod"] or self.project in self.ours())

    def leave(self, name: str) -> str:
        """The first step of another work has failed: the open one is put aside, or "drop" would
        mean it. What is not saved stays open; then in words that it does."""
        if not self.project or not name or name.casefold() == self.project.casefold():
            return ""
        if not self.data["saved"] and (self.things or self.hidden):
            return f" The work {self.project!r} is still open and not saved."
        if self.things or self.hidden:
            self._store.set("works", {**self.works(), self.project: self.data})
        self.clear()
        return " No work is open now."

    # -- Things --------------------------------------------------------------------------------

    @property
    def things(self) -> dict[str, Thing]:
        return self.data["things"]  # type: ignore[no-any-return]

    @property
    def hidden(self) -> dict[str, dict[str, Any]]:
        """Things of the game that were cleared away, by their FormID in hex."""
        return self.data.setdefault("hidden", {})  # type: ignore[no-any-return]

    def rows(self) -> dict[str, dict[str, Any]]:
        """What Krypton knows, by its ids."""
        out: dict[str, dict[str, Any]] = {}
        offset: int | None = 0
        while offset is not None:
            page = krypton.order("build", do="list", offset=offset)
            out |= {row["id"]: row for row in page["objects"]}
            following = page.get("next_offset")
            offset = following if following is not None and following > offset else None
        return out

    def check(self) -> list[str]:
        """Forget what is no longer in Krypton: the player removed it."""
        if not self.things:
            return []
        rows = self.rows()
        gone = [n for n, thing in self.things.items() if thing["id"] not in rows]
        for number in gone:
            del self.things[number]
        return gone

    def ref_of(self, number: str) -> int:
        row = self.rows().get(self.things[number]["id"])
        return int(row["form_id"]) if row else 0

    def _reach(self, wanted: dict[str, Thing | None]) -> None:
        """Things in the game whose place is not loaded. Krypton takes them away when it is loaded
        again (since 1.16.3; before, they stayed there for good), but moving them from afar is not
        safe. Those without a reference are only written down: they can change from anywhere."""
        rows, far, places = self.rows(), [], set()
        self.note = ""
        for number in wanted:
            if number not in self.things:
                continue
            row = rows.get(self.things[number]["id"], {})
            ref = int(row.get("form_id") or 0)
            now = get_ref_details(ref) if ref else None
            if ref and (now is None or not now.is_3d_loaded):  # None: the game has put it aside
                far.append(number)
                places.add(str(row.get("place") or "another place"))
        if not far:
            return
        names, where = ", ".join(f"w{n}" for n in far), "; ".join(sorted(places))
        if all(wanted[n] is None for n in far) and krypton.version() >= (1, 16, 3):
            self.note = f" {names} will vanish when the place is loaded again: {where}."
            return
        raise ValueError(
            f"nothing was changed: {names} cannot be changed from here, the place is not loaded. "
            f"Go there first: {where}"
        )

    def _put(self, thing: Thing) -> Thing:
        x, y, z = thing["pos"]
        row = krypton.order(
            "build", do="place", form_id=thing["form"], x=x, y=y, z=z,
            yaw=math.remainder(thing["yaw"], 360.0), scale=thing["scale"],
        )  # fmt: skip
        return {**thing, "id": row["id"]}

    def _take(self, thing: Thing) -> None:
        for kind in extras.KINDS:
            if thing.get(kind):
                self._strip(thing, kind)
        try:
            krypton.order("build", do="remove", id=thing["id"])
        except krypton.KryptonError as exc:
            if exc.code not in ("no_such", "not_ours"):
                raise

    async def change(self, wanted: dict[str, Thing | None], what: str) -> dict[str, Any]:
        """One step: numbers with how they shall be; None takes a thing away."""
        self._reach(wanted)
        before = {n: self.things.get(n) for n in wanted}
        step = {"step": len(self.data["steps"]) + 1, "what": what, "before": before}
        self.data["steps"].append(step)
        self.data["saved"] = False
        try:
            await self._apply(wanted)
        except Exception:
            self.save()  # what was done is known and can be undone
            raise
        self.save()
        return step

    async def _apply(self, wanted: dict[str, Thing | None]) -> None:
        for number, thing in wanted.items():
            old = self.things.get(number)
            if old is not None and thing is not None and _same(old, thing):
                continue
            new = self._put(thing) if thing is not None else None
            if old is not None:
                self._take(old)
            if new is None:
                self.things.pop(number, None)
                continue
            self.things[number] = new
            if any(new.get(kind) for kind in extras.KINDS):
                await self.dress(number)

    # -- Things of the game --------------------------------------------------------------------

    @contextlib.contextmanager
    def _panel(self) -> Iterator[None]:
        """Some orders of Krypton need its panel; it is closed again."""
        was_open = bool(krypton.order("state")["panel"])
        if not was_open:
            krypton.order("panel", open=True)
        try:
            yield
        finally:
            if not was_open:
                krypton.order("panel", open=False, discard=True)

    async def hide(self, items: Sequence[clearing.Item]) -> tuple[dict[str, Any], list[str]]:
        """One step: clear things of the game away. Also in words which ones Krypton refused."""
        hid: list[str] = []
        refused = []
        step = {"step": len(self.data["steps"]) + 1, "what": "cleared", "before": {}, "hid": hid}
        with self._panel():
            for item in items:
                try:
                    krypton.order("edit", do="delete", form_id=item.ref)
                except krypton.KryptonError as exc:
                    refused.append(f"{item}: {exc}")
                    continue
                hid.append(f"0x{item.ref:X}")
                self.hidden[hid[-1]] = {"name": item.name, "place": item.place}
                await sleep(0.02, pause_in_menus=False)
        if hid:
            step["what"] = f"cleared {len(hid)}"
            self.data["steps"].append(step)
            self.data["saved"] = False
            self.data["edits"] = True
            self.save()
        return step, refused

    def _bring_back(self, keys: Iterable[str]) -> None:
        """Show cleared things again; all of them must be loaded, else nothing is done."""
        keys = [key for key in keys if key in self.hidden]
        far = [self.hidden[key] for key in keys if get_ref_details(int(key, 16)) is None]
        if far:
            places = "; ".join(sorted({one["place"] for one in far if one["place"]}))
            raise ValueError(
                "nothing was changed: the place of the cleared things is not loaded. Go there "
                f"first{f': {places}' if places else ''}"
            )
        if not keys:
            return
        with self._panel():
            for key in keys:
                try:
                    krypton.order("edit", do="restore", form_id=int(key, 16))
                except krypton.KryptonError as exc:
                    if exc.code != "not_ours":  # the player has brought it back already
                        raise
                del self.hidden[key]

    def number(self) -> str:
        self.data["next"] += 1
        return str(self.data["next"] - 1)

    async def undo(self, number: int) -> str:
        """Take back a step: the last one that touched its things."""
        steps = self.data["steps"]
        step = next((s for s in steps if s["step"] == number and not s.get("undone")), None)
        if step is None:
            raise ValueError(f"there is no step {number} to take back")
        later = [
            s["step"] for s in steps
            if s["step"] > number and not s.get("undone") and set(s["before"]) & set(step["before"])
        ]  # fmt: skip
        if later:
            raise ValueError(f"step {later[-1]} changed the same things later: undo that one first")
        self._reach(step["before"])
        self._bring_back(step.get("hid", ()))
        self.data["saved"] = False
        await self._apply(step["before"])
        step["undone"] = True
        self.save()
        return str(step["what"])

    def drop(self) -> tuple[int, bool]:
        """Take everything away, the project with it. False: the game has the plugin of its mod
        loaded, so the project stays, empty, until the mod is off (see `sweep`)."""
        self.check()
        self._reach(dict.fromkeys(self.things))
        self._bring_back(list(self.hidden))
        count = len(self.things)
        for number in list(self.things):
            self._take(self.things.pop(number))
        self.save()
        if theirs := self._theirs(self.project):
            self.keep()  # without what was ours
            self._store.set("projects", [p for p in self.ours() if p != self.project])
            self.note += (
                f" The project {self.project!r} stays: it holds {theirs} things of the player."
            )
            self.clear()
            return count, True
        gone = self.project not in self.ours() or self._delete(self.project)
        if not gone:
            krypton.order("build", do="use_set", name=self.project, format="json")
            self._write()  # else the things are back after a restart
            self._store.set("empty", [*self._store.get("empty", []), self.project])
        self.clear()
        return count, gone

    def _theirs(self, project: str) -> int:
        """How many things in a project are not from here: the player has added them."""
        ours = {thing["id"] for thing in self.things.values()}
        rows = self.rows().items()
        return sum(row.get("set") == project and key not in ours for key, row in rows)

    def _delete(self, project: str) -> bool:
        if self._theirs(project):
            return False
        known = [p["name"] for p in krypton.order("project")["projects"]]
        if project in known:
            try:
                krypton.order("project", do="delete", name=project, sure=True)
            except krypton.KryptonError:
                return False
        self._store.set("projects", [p for p in self.ours() if p != project])
        return True

    def sweep(self) -> None:
        """Delete the empty projects that could not be deleted when they were dropped."""
        empty = self._store.get("empty", [])
        if empty:
            self._store.set("empty", [p for p in empty if p in self.ours() and not self._delete(p)])

    def _write(self) -> dict[str, Any]:
        """Save the set; with the things of the game that were cleared away, if there were any."""
        return krypton.order("build", do="save", world_edits=self.data.get("edits") or None)

    def keep(self) -> list[str]:
        """Write the project. Only what was placed from here goes into it."""
        known = [s["name"] for s in krypton.order("build", do="sets")["sets"]]
        if self.project in known and self.project not in self.ours():
            raise ValueError(f"a project {self.project!r} has appeared that is not from here")
        do = "use_set" if self.project in known else "new_set"
        krypton.order("build", do=do, name=self.project, format="json")
        done = self._write()
        if not done["ok"]:
            raise ValueError(f"Krypton did not save it: {done['problem']}")
        if self.project not in self.ours():
            self._store.set("projects", [*self.ours(), self.project])
        self.data["saved"] = True
        self.save()
        return list(done["warnings"])

    def export(self, mod: str) -> str:
        """Write the project as a mod of its own; the words of Krypton about it."""
        self.keep()
        mod = mod or self.data["mod"] or self.project
        plan = krypton.order("export", do="check", project=self.project, mod=mod)
        if plan["problem"]:
            raise ValueError(f"the mod cannot be written: {plan['problem']}")
        in_use = any(
            p["name"] == self.project and p.get("in_use")
            for p in krypton.order("project")["projects"]
        )
        ours = {thing["id"] for thing in self.things.values()}
        loose = sum(not row.get("set") and key not in ours for key, row in self.rows().items())
        if in_use and loose:  # Krypton saves the project in use together with all that is not saved
            raise ValueError(
                f"the work is kept, but the mod was not written: {self.project!r} is the project "
                f"in use in Krypton, and {loose} unsaved things of the player would go into it. "
                "Ask them to save those into a project of their own, or to use another project"
            )
        again = plan["target"] == "again"
        if plan["target"] == "taken" or (again and self.data["mod"] != mod):
            raise ValueError(f"there is a mod {mod!r} already: give another `mod` name")
        done = krypton.order(
            "export", do="write", project=self.project, mod=mod, again=again or None
        )
        self.data["mod"] = mod
        self.save()
        return f"{done['plugin']}. {done['note'] or ''}".strip()

    # -- Light, sound, effects -----------------------------------------------------------------

    def _strip(self, thing: Thing, kind: str) -> None:
        try:
            krypton.order("rule", kind=kind, do="remove", scope="ref", key=f"placed:{thing['id']}")
        except krypton.KryptonError as exc:
            if exc.code != "not_ours":  # there is none
                raise

    async def dress(self, number: str) -> None:
        """Give a thing its light, sound and effects. Krypton needs its panel for that, and
        it is closed again."""
        thing = self.things[number]
        ref = await until(lambda: self.ref_of(number), 5.0, every=0.2)
        if not ref:
            raise ValueError(
                f"thing {number} is not in the world yet, so it got no light, sound or effect"
            )
        with self._panel():
            for kind in extras.KINDS:
                if items := extras.items(thing, kind):
                    rule = {"kind": kind, "form_id": ref, "scope": "ref"}
                    krypton.order("rule", do="preview", params={"items": items}, **rule)
                    krypton.order("rule", do="save", **rule)

    # -- The place for pictures ----------------------------------------------------------------

    def view_of(self, at: Vec3) -> dict[str, Any] | None:
        me = get_player()
        cell = me.cell_name if me is not None else ""
        for view in self.data["views"]:
            if view["cell"] == cell and math.dist(view["at"], (at.x, at.y, at.z)) < 130:
                return view  # type: ignore[no-any-return]
        return None


def _same(one: Thing, other: Thing) -> bool:
    return all(one.get(key) == other.get(key) for key in _FIELDS)


def numbers(raw: Iterable[Any], work: Work) -> list[str]:
    out = [str(n).strip().lstrip("#wW") for n in raw]
    unknown = [n for n in out if n not in work.things]
    if unknown:
        raise ValueError(f"no such things here: {', '.join(unknown)}")
    return out
