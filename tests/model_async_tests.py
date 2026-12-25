import asyncio
from pathlib import Path
import sys
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from simple_model import Model


class Files:
    async def select(self, request):
        return request.get("path")


class Services:
    async def call(self, name, value):
        return name + str(value)


async def main():
    model = Model(SimpleNamespace(files=Files(), services=Services()))
    assert await model.choose_file({"path": "test.txt"}) == "test.txt"
    assert await model.call_service("sample", 3) == "sample3"


asyncio.run(main())
print("Model asynchronous file and service adapters passed")
