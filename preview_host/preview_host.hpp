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
        bool editing, running;                         ///< 中央会话及当前运行态；回调只能操作宿主自己的隔离状态。
        const Simple::NativeGui::UiDocument &document; ///< 同次冻结文档，只能在回调期间借用。
    };

    /// @brief 受信任原生宿主的同步接合。所有回调限预览 owner 线程，所有者必须覆盖宿主会话。
    struct Host
    {
        std::function<Simple::Status(Page)>
            configure; ///< 挂载前注册控件、配置字体、资源与拥有型模拟模型；不得启动真实服务。
        std::function<std::unique_ptr<Control>(std::unique_ptr<Control>)>
            wrap; ///< 接管 UiHost 并返回窗口根；必须保留它。
        std::function<Simple::Status(Page, UiComponent &)>
             mounted;           ///< 挂载后同步初始化控件。组件指针在重建前退役，不得跨回调保存页面引用。
        bool native_runtime {}; ///< 运行和停止均重新 configure 隔离模型；为假时运行沿通用脚本宿主。
    };

    /// @brief 将项目原始命令行转交独立预览宿主，标准输出保留给协议。
    /// @param host 可选原生接合；中央会话和独立预览使用同一 UiHost 及正式重置路径。
    /// @return 关闭正常返回 0。配置、挂载或绘制失败向工作台报告诊断并返回非零。
    int run(int argc, char **argv, Host host = {});
} // namespace StudioPreview
