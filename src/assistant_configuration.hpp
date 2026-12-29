#pragma once
#include "widgets.hpp"
#include <libsimple/native_gui/popup.hpp>
#include <libsimple/core/io/atomic_file_writer.hpp>
#include <nlohmann/json.hpp>

namespace StudioProject
{
    struct AssistantConfiguration
    {
        Simple::Path                    path;
        bool                            configuration_exists {};
        nlohmann::json                  original;
        Simple::NativeGui::FormFlyout  *form {};
        Simple::NativeGui::TextBox     *url {}, *model {}, *environment {}, *context {}, *output {};
        Simple::NativeGui::PasswordBox *secret {};
        Simple::NativeGui::ComboBox    *authentication {}, *reasoning {};
        Simple::NativeGui::TextBlock   *location {}, *hint {};
    };
} // namespace StudioProject
