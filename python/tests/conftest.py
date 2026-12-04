from __future__ import annotations

import pytest

from spf._backend import InMemoryBackend, reset_backend, set_backend
from spf.behaviors import behavior_manager
from spf.events import bus
from spf.mechanics import registry
from spf.tasks import task_runner
from spf.timers import scheduler
from spf.ui import ui_manager


@pytest.fixture(autouse=True)
def isolated_spf_runtime(tmp_path):
    """Provide a fresh InMemoryBackend and clean SPF singletons per test."""
    scripts_dir = tmp_path / "scripts"
    scripts_dir.mkdir(parents=True, exist_ok=True)
    backend = InMemoryBackend(scripts_dir=scripts_dir)
    set_backend(backend)
    behavior_manager.clear_all()
    task_runner.clear_all()
    ui_manager.clear_all()
    registry.deactivate_all()
    scheduler.clear_all()
    bus.clear_all()
    try:
        yield backend
    finally:
        behavior_manager.clear_all()
        task_runner.clear_all()
        ui_manager.clear_all()
        registry.deactivate_all()
        scheduler.clear_all()
        bus.clear_all()
        reset_backend()
