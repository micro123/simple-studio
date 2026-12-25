"""Small Python model facade shared by GUI and ordinary script hosts."""

from __future__ import annotations

import inspect
import asyncio
from copy import deepcopy


def action(function):
    """Expose a method as a script action."""
    function.__simple_action__ = True
    return function


class _Property:
    def __init__(self, name, default):
        self.name = name
        self.default = default


class ModelMeta(type):
    def __new__(mcls, name, bases, namespace):
        cls = super().__new__(mcls, name, bases, namespace)
        properties = {}
        methods = {}
        for base in bases:
            properties.update(getattr(base, "__simple_properties__", {}))
            methods.update(getattr(base, "__simple_actions__", {}))
        annotations = namespace.get("__annotations__", {})
        for key, default in namespace.items():
            if (
                key.startswith("_")
                or callable(default)
                or isinstance(default, (staticmethod, classmethod))
            ):
                continue
            properties[key] = _Property(key, default)
        for key in annotations:
            if key.startswith("_"):
                continue
            properties.setdefault(key, _Property(key, namespace.get(key, None)))
        for key, value in namespace.items():
            if callable(value) and getattr(value, "__simple_action__", False):
                methods[key] = value
        cls.__simple_properties__ = properties
        cls.__simple_actions__ = methods
        return cls


class Model(metaclass=ModelMeta):
    """Base class for script models.

    Field assignment publishes one validated value through the host bridge.
    """

    def __init__(self, host, args=None):
        object.__setattr__(self, "_simple_host", host)
        object.__setattr__(self, "_simple_values", {})
        for name, field in self.__simple_properties__.items():
            value = field.default() if callable(field.default) else field.default
            self._simple_values[name] = value

    def __getattribute__(self, name):
        values = object.__getattribute__(self, "__dict__").get("_simple_values")
        if values is not None and name in values:
            return values[name]
        return object.__getattribute__(self, name)

    def __setattr__(self, name, value):
        values = self.__dict__.get("_simple_values")
        if values is None or name not in values:
            return object.__setattr__(self, name, value)
        values[name] = value
        self._simple_host.properties.set(name, value)

    def after(self, delay_ms, callback):
        name = callback.__name__
        return self._simple_host.timers.after(delay_ms, name)

    async def choose_file(self, request):
        """Use an injected asynchronous file service and return None on cancel."""
        service = getattr(self._simple_host, "files", None)
        if service is None:
            return None
        return await service.select(request)

    async def call_service(self, name, *arguments):
        service = getattr(self._simple_host, "services", None)
        if service is None:
            raise RuntimeError("script service is unavailable")
        return await service.call(name, *arguments)


class ObservableList(list):
    """List that publishes one replacement value after a mutation."""

    def __init__(self, values=(), changed=None):
        super().__init__(values)
        self._changed = changed

    def _publish(self):
        if self._changed:
            self._changed(deepcopy(list(self)))

    def append(self, value):
        super().append(value)
        self._publish()

    def extend(self, values):
        super().extend(values)
        self._publish()

    def __setitem__(self, key, value):
        super().__setitem__(key, value)
        self._publish()

    def __delitem__(self, key):
        super().__delitem__(key)
        self._publish()


def descriptor(module_id, model):
    """Build the legacy module descriptor from a Model class."""
    properties = []
    for field in model.__simple_properties__.values():
        value = field.default() if callable(field.default) else field.default
        kind = (
            "bool"
            if isinstance(value, bool)
            else "i64"
            if isinstance(value, int)
            else "f64"
            if isinstance(value, float)
            else "string"
        )
        properties.append({"name": field.name, "kind": kind, "default": value})
    methods = []
    for name, function in model.__simple_actions__.items():
        parameters = [
            {"name": parameter, "kind": "string"}
            for parameter in list(inspect.signature(function).parameters)[1:]
        ]
        methods.append(
            {"name": name, "callback": name, "result": "void", "parameters": parameters}
        )
    return {"module_id": module_id, "properties": properties, "methods": methods}
