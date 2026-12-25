"""Validate cancellation and late replies through the embedded model source."""

import asyncio
from types import SimpleNamespace
from model_runtime import simple


async def main():
    released = []
    native = SimpleNamespace(
        create=lambda *args: 1, call=lambda *args: 2, release=released.append
    )
    model = simple.Model(SimpleNamespace(native=native))
    task = asyncio.create_task(model.call_service("counter.math", "increment", 3))
    await asyncio.sleep(0)
    model._service_completed(1, {"ok": True, "value": "handle"})
    await asyncio.sleep(0)
    model._service_completed(2, {"ok": True, "value": 4})
    assert await task == 4 and released == ["handle"]
    task = asyncio.create_task(model.call_service("counter.math", "increment", 0))
    await asyncio.sleep(0)
    task.cancel()
    await asyncio.gather(task, return_exceptions=True)
    model._service_completed(1, {"ok": True, "value": "late"})
    assert task.cancelled() and released == ["handle", "late"] and not model._requests
    task = asyncio.create_task(model.files.open())
    await asyncio.sleep(0)
    task.cancel()
    await asyncio.gather(task, return_exceptions=True)
    model._file_selected("late")
    assert task.cancelled() and not model.fileDialog and model.files.pending is None


asyncio.run(main())
print("Model service release and late cancellation passed")
