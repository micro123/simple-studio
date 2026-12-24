#pragma once
#include <libsimple/native_gui/ui_document.hpp>

namespace StudioPreview
{
    /// @brief 独立预览程序的入口。项目提供 main 并将原始命令行转交本函数，返回进程退出码。
    /// @param configure 可选的同步注册函数。仅在预览线程调用一次，在捕获页面类型快照前注册控件、
    /// 补充模型或资源。上下文只在调用期间借用，借用模型的所有者须一并放入上下文。
    /// @return 关闭正常返回 0。配置、挂载或绘制失败向工作台报告诊断并返回非零。标准输出留给预览协议。
    int run(int argc, char **argv, Simple::Status (*configure)(Simple::NativeGui::UiContext &) = nullptr);
} // namespace StudioPreview
