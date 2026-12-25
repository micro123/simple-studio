import asyncio
from types import SimpleNamespace


from model_runtime import simple

Model = simple.Model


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
