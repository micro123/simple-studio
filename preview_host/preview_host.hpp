#pragma once
#include <libsimple/native_gui/application.hpp>
#include <libsimple/native_gui/preview_settings.hpp>

namespace StudioPreview
{
    using Simple::NativeGui::Application;
    using Simple::NativeGui::Control;
    using Simple::NativeGui::UiComponent;
    using Simple::NativeGui::UiContext;

    /// @brief 配置页面时借用本次预览的应用与参数。仅在预览线程同步调用，返回后不得保存参数引用。
    struct Page
    {
        Application                                   &app; ///< 已创建的预览窗口及文本服务，允许注册项目字体。
        UiContext                                     &ui;  ///< 挂载使用的上下文，借用模型的所有者须覆盖页面生命周期。
        const Simple::NativeDesigner::PreviewSettings &settings;  ///< 已校验并选定 A 或 B 组的设置。
        std::string_view                               component; ///< 本次实例化的组件名。
        bool                                           dark;      ///< 当前预览主题。
    };

    /// @brief 将项目原始命令行转交独立预览宿主，标准输出保留给协议。
    /// @param configure 可选同步回调，在实例化前注册控件、字体、模型及资源。
    /// @param wrap 可选同步回调，接管已实例化的页面，返回包含该页面的窗口根控件。
    /// @return 关闭正常返回 0。配置、挂载或绘制失败向工作台报告诊断并返回非零。
    int run(int argc, char **argv, std::function<Simple::Status(Page)> configure = {},
            std::function<std::unique_ptr<Control>(std::unique_ptr<UiComponent>)> wrap = {});
} // namespace StudioPreview
