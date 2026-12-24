#pragma once
#include <libsimple/native_gui/automation_endpoint.hpp>
#include <libsimple/native_gui/buttons.hpp>
#include <iostream>

using namespace Simple;
using namespace Simple::NativeGui;

template <class T>
T take(Result<T> result)
{
    if (!result)
    {
        throw std::runtime_error(result.error().describe());
    }
    if constexpr (!std::is_void_v<T>)
    {
        return std::move(*result);
    }
}
