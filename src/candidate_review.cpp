#include "workbench.hpp"
#include "candidate_review.hpp"
#include "canvas_protocol.hpp"
#include "profile.hpp"
#include <libsimple/core/utils/uuid.hpp>
#include <libsimple/extras/crypto/crypto.hpp>
#include <libsimple/native_gui/ui_catalog.hpp>
#include <libsimple/image/image_asset.hpp>
#include <libsimple/native_gui/layout_analysis.hpp>
#include <fstream>
#include <sstream>

namespace StudioProject
{
    using namespace StudioUi;
    namespace fs = std::filesystem;
    using Json   = nlohmann::json;
    using namespace std::chrono_literals;

    static str editor_version(const UiSourceBuffer &document)
    {
        const auto &text = document.text();
        return "editor:" + std::to_string(document.revision()) + ":" +
               Crypto::hex_encode(take(Crypto::sha256({reinterpret_cast<const u8 *>(text.data()), text.size()})))
                   .substr(0, 16);
    }

    static bool review_name(const str &name)
    {
        auto path = fs::u8path(name);
        if (path.empty() || path.has_root_path() || path != path.lexically_normal() || path.extension() != ".gui" ||
            name.contains('\\') || name.contains('\0'))
        {
            return false;
        }
        for (const auto &part : path)
        {
            const auto text = part.string();
            if (text.starts_with('.') || text.starts_with("build") || text == "node_modules" || text == "__pycache__")
            {
                return false;
            }
        }
        return true;
    }

    bool Workbench::candidate_saving() const
    {
        return candidate_review && candidate_review->saving;
    }

    bool Workbench::candidate_current(const CandidateReview &review) const
    {
        if (review.region != visual_region)
        {
            return false;
        }
        if (!active || index.files[*active].name != review.page || !preview || !preview->editing ||
            !*preview->editing || preview->component != review.component)
        {
            return false;
        }
        auto config = StudioProfile::read(root, fs::u8path(review.page));
        if (!config)
        {
            return false;
        }
        (*config)["dark"] = preview_dark.value_or(config->value("dark", false));
        if (preview_language)
        {
            (*config)["language"] = *preview_language;
        }
        StudioProfile::apply_sample(*config, sample_mode);
        if (*config != review.config)
        {
            return false;
        }
        if (selected != review.selection || design_node != review.selected_node)
        {
            return false;
        }
        if (std::ranges::count_if(index.files,
                                  [](const File &f)
                                  {
                                      return f.page() && f.present();
                                  }) != review.versions.size())
        {
            return false;
        }
        for (const auto &[name, version] : review.versions)
        {
            auto file = std::ranges::find(index.files, name, &File::name);
            if (file == index.files.end() || !file->present() || file->session.document() != version.first ||
                version.first->revision() != version.second || (file->session.path() && !file->session.check_saved()))
            {
                return false;
            }
        }
        for (const auto &[name, file] : review.unopened)
        {
            if (!file.check_saved() || std::ranges::find(index.files, name, &File::name) != index.files.end())
            {
                return false;
            }
        }
        return true;
    }

    Json Workbench::candidate_request(const Json &request, const str &scope)
    try
    {
        const auto operation = request.at("op").get<str>();
        if (operation == "status" || operation == "show")
        {
            if (!candidate_review || candidate_review->id != request.at("id").get<str>())
            {
                throw std::runtime_error("候选已失效");
            }
            if (operation == "show")
            {
                pending.push_back(
                    [this, id = candidate_review->id]
                    {
                        if (candidate_review && candidate_review->id == id)
                        {
                            show_candidate();
                        }
                    });
            }
            return {
                {"id",      candidate_review->id     },
                {"phase",   candidate_review->phase  },
                {"message", candidate_review->message}
            };
        }
        if (operation != "prepare")
        {
            throw std::runtime_error("候选端点仅允许准备和状态查询");
        }
        if (!active || !index.files[*active].page() || !preview || !canvas_ready || !preview->editing ||
            !*preview->editing || preview->stale)
        {
            throw std::runtime_error("请先在编辑模式打开当前场景并等待画布就绪");
        }
        if (candidate_review && candidate_review->saving)
        {
            throw std::runtime_error("请先完成当前已应用的草稿事务");
        }
        if (window.has_text_composition())
        {
            throw std::runtime_error("请先完成输入法组合");
        }
        const auto &edits = request.at("edits");
        if (!edits.is_array() || edits.empty() || edits.size() > 64)
        {
            throw std::runtime_error("候选需要1至64份GUI文件");
        }
        auto review           = std::make_unique<CandidateReview>();
        review->id            = Guid {}.to_string();
        review->page          = index.files[*active].name;
        review->component     = preview->component;
        review->selection     = selected;
        review->selected_node = design_node;
        review->region        = visual_region;
        if (request.contains("reference") && !request["reference"].is_null())
        {
            const auto &reference = request.at("reference");
            const auto  url       = reference.at("data_url").get<str>();
            const auto  comma     = url.find(',');
            if (comma == str::npos || url.size() > 2 * 1024 * 1024)
            {
                throw std::runtime_error("参考图片无效或超过2MiB");
            }
            const auto kind = url.substr(0, comma);
            if (kind == "data:image/png;base64")
            {
                review->reference_extension = ".png";
            }
            else if (kind == "data:image/jpeg;base64")
            {
                review->reference_extension = ".jpg";
            }
            else if (kind == "data:image/webp;base64")
            {
                review->reference_extension = ".webp";
            }
            else
            {
                throw std::runtime_error("参考图片格式无效");
            }
            review->reference = take(Crypto::base64_decode(std::string_view(url).substr(comma + 1)));
            auto image        = take(Simple::Image::inspect(
                {reinterpret_cast<const std::byte *>(review->reference.data()), review->reference.size()}));
            if (u64(image.metadata().width) * image.metadata().height > 16 * 1024 * 1024)
            {
                throw std::runtime_error("参考图片尺寸超过预算");
            }
            review->reference_name = reference.at("name").get<str>().substr(0, 256);
        }
        review->config         = take(StudioProfile::read(root, fs::u8path(review->page)));
        review->config["dark"] = preview_dark.value_or(review->config.value("dark", false));
        if (preview_language)
        {
            review->config["language"] = *preview_language;
        }
        StudioProfile::apply_sample(review->config, sample_mode);
        std::map<str, str> before;
        for (const auto &file : index.files)
        {
            if (!file.page() || !file.present())
            {
                continue;
            }
            if (file.session.path())
            {
                take(file.session.check_saved());
            }
            if (file.session.document()->error())
            {
                throw std::runtime_error(file.name + " 有语法错误，请先修复");
            }
            before[file.name]           = file.session.document()->text();
            review->versions[file.name] = {file.session.document(), file.session.document()->revision()};
        }
        std::set<str> targets;
        size_t        total = 0;
        for (const auto &item : edits)
        {
            const auto name = item.at("file").get<str>();
            if (!review_name(name) || fs::weakly_canonical(root / fs::u8path(name)) != root / fs::u8path(name) ||
                (!scope.empty() && scope != name) || !targets.insert(name).second)
            {
                throw std::runtime_error("候选路径无效、重复或超出关联范围");
            }
            const auto after = item.at("after").get<str>();
            total += after.size();
            if (total > 8 * 1024 * 1024)
            {
                throw std::runtime_error("候选超过8MiB");
            }
            auto parsed = take(UiSourceBuffer::create(after, name));
            if (parsed->error())
            {
                throw std::runtime_error(name + " 候选语法错误：" + parsed->error()->message);
            }
            auto                            file    = std::ranges::find(index.files, name, &File::name);
            const bool                      created = item.at("created").get<bool>();
            std::shared_ptr<UiSourceBuffer> document;
            u64                             revision = 0;
            str                             original, disk_before;
            if (created)
            {
                if (!scope.empty() || fs::exists(root / fs::u8path(name)) ||
                    (file != index.files.end() && file->present()))
                {
                    throw std::runtime_error("新文件已存在或不能在此关联范围创建");
                }
                if (file != index.files.end())
                {
                    document = file->session.document();
                }
                else
                {
                    document = std::shared_ptr<UiSourceBuffer>(take(UiSourceBuffer::create("", name)));
                }
            }
            else
            {
                NativeDesigner::SourceFile *session;
                if (file == index.files.end())
                {
                    auto loaded =
                        take(NativeDesigner::SourceFile::open(take(StudioProfile::local(root, fs::u8path(name)))));
                    auto inserted = review->unopened.emplace(name, std::move(loaded));
                    session       = &inserted.first->second;
                    before[name]  = session->document()->text();
                }
                else
                {
                    if (!file->present())
                    {
                        throw std::runtime_error("目标当前不存在：" + name);
                    }
                    session = &file->session;
                }
                document = session->document();
                str disk_text;
                if (session->path())
                {
                    take(session->check_saved());
                    const auto disk = take(read_ui_source_file(*session->path()));
                    disk_before = disk_text = disk.text;
                    take(session->check_saved());
                }
                else if (fs::exists(root / fs::u8path(name)))
                {
                    throw std::runtime_error("未保存文件的磁盘目标已出现：" + name);
                }
                if ((file == index.files.end() || !tabs.contains(size_t(file - index.files.begin()))) &&
                    item.at("version").get<str>().starts_with("disk:"))
                {
                    const auto token =
                        "disk:" +
                        Crypto::hex_encode(
                            take(Crypto::sha256({reinterpret_cast<const u8 *>(disk_text.data()), disk_text.size()})))
                            .substr(0, 16);
                    if (item.at("version").get<str>() != token || disk_text != document->text())
                    {
                        throw std::runtime_error(name + " 磁盘版本冲突");
                    }
                }
                else if (item.at("version").get<str>() != editor_version(*document))
                {
                    throw std::runtime_error(name + " 版本冲突，请重新查询");
                }
                original = document->text();
                if (original != item.at("before").get<str>())
                {
                    throw std::runtime_error(name + " 原文已变化");
                }
            }
            revision = document->revision();
            if (original == after)
            {
                continue;
            }
            review->changes.push_back(
                {name, original, after, disk_before, revision, created,
                 created || (file == index.files.end() ? !review->unopened.at(name).path() : !file->session.path()),
                 document});
        }
        if (review->changes.empty())
        {
            throw std::runtime_error("候选没有实际修改");
        }
        if (review->region)
        {
            const auto &region = *review->region;
            const auto  file   = std::ranges::find(index.files, region.file, &File::name);
            if (file == index.files.end() || file->session.document()->revision() != region.revision ||
                file->session.document()->snapshot()->digest != region.digest)
            {
                throw std::runtime_error("视觉检查范围已过期，请重新框选并限定范围");
            }
            for (const auto &change : review->changes)
            {
                if (change.created || change.name != region.file ||
                    !within_visual_region(change.before, change.after, region.source))
                {
                    throw std::runtime_error("候选修改超出已限定的视觉检查范围");
                }
            }
            review->tree_diff = "本地范围约束：" + region.file + "，仅允许字节 " + std::to_string(region.source.begin) +
                                ".." + std::to_string(region.source.end) + " 内的更改。\n";
        }
        review->diff.clear();
        for (const auto &change : review->changes)
        {
            review->diff += "--- " + change.name + " (当前草稿)\n+++ " + change.name + " (候选)\n";
            std::istringstream old(change.before), next(change.after);
            str                line;
            while (std::getline(old, line))
            {
                review->diff += "-" + line + "\n";
            }
            while (std::getline(next, line))
            {
                review->diff += "+" + line + "\n";
            }
        }
        if (review->diff.size() > 2 * 1024 * 1024)
        {
            throw std::runtime_error("差异过大");
        }
        for (const auto &change : review->changes)
        {
            auto declared = [](const str &text, const str &file)
            {
                std::map<str, str> fields;
                const auto         buffer = take(UiSourceBuffer::create(text, file));
                if (!buffer->snapshot())
                {
                    return fields;
                }
                const auto &nodes = buffer->snapshot()->nodes;
                for (const auto &node : nodes)
                {
                    str              path = node.component + ":";
                    std::vector<str> names;
                    for (auto *current = &node; current;
                         current       = current->parent ? &nodes[current->parent - 1] : nullptr)
                    {
                        names.push_back(current->name.empty() ? ("匿名@" + std::to_string(current->declaration.begin))
                                                              : current->name);
                    }
                    for (auto name = names.rbegin(); name != names.rend(); ++name)
                    {
                        path += "/" + *name;
                    }
                    fields[path + " 类型"] = node.type;
                    for (const auto &property : node.properties)
                    {
                        fields[path + "." + property.name] =
                            text.substr(property.value.begin, property.value.end - property.value.begin);
                    }
                }
                return fields;
            };
            const auto old_fields = declared(change.before, change.name),
                       new_fields = declared(change.after, change.name);
            review->tree_diff += "文件 " + change.name + " 源码声明变化：\n";
            for (const auto &[key, value] : old_fields)
            {
                if (!new_fields.contains(key))
                {
                    review->tree_diff += "- " + key + " = " + value + "\n";
                }
                else if (new_fields.at(key) != value)
                {
                    review->tree_diff += "~ " + key + " : " + value + " → " + new_fields.at(key) + "\n";
                }
            }
            for (const auto &[key, value] : new_fields)
            {
                if (!old_fields.contains(key))
                {
                    review->tree_diff += "+ " + key + " = " + value + "\n";
                }
            }
        }
        review->scope        = take(TaskScope::create(app.runtime().task_environment()));
        const auto directory = Workspace::state_dir() / "reviews" / review->id;
        review->rendering    = take(review->scope->submit(
            [project    = root,
             executable = static_preview_host(),
             directory,
             page      = review->page,
             component = review->component,
             config    = review->config,
             before    = std::move(before),
             changes   = review->changes,
             software  = window.statistics().renderer_api == RenderApi::Software](TaskContext &ctx) mutable
            {
                return render_candidate(project,
                                        executable,
                                        directory,
                                        page,
                                        component,
                                        config,
                                        std::move(before),
                                        std::move(changes),
                                        software,
                                        ctx.stop.stop_token());
            }));
        if (candidate_review && candidate_review->dialog)
        {
            auto *old_dialog = candidate_review->dialog;
            old_dialog->close();
            pending.push_back(
                [this, id = old_dialog->id()]
                {
                    body->remove(id);
                });
        }
        candidate_review = std::move(review);
        pending.push_back(
            [this, id = candidate_review->id]
            {
                if (candidate_review && candidate_review->id == id)
                {
                    show_candidate();
                }
            });
        return {
            {"id",      candidate_review->id              },
            {"phase",   "preparing"                       },
            {"message", "候选仅在本地准备，请在工作台审阅"}
        };
    }
    catch (const std::exception &error)
    {
        return {
            {"error", error.what()}
        };
    }

    void Workbench::poll_candidate()
    {
        if (!candidate_review)
        {
            return;
        }
        auto &review = *candidate_review;
        if (review.rendering && review.rendering->state() != TaskState::Pending &&
            review.rendering->state() != TaskState::Running)
        {
            auto result = review.rendering->take_result();
            review.rendering.reset();
            if (review.phase != "preparing")
            {
                result = std::unexpected(Error {ErrorKind::Cancelled, "studio.review", 0, "候选已终止"});
            }
            else if (!result)
            {
                review.phase   = "failed";
                review.message = result.error().message;
            }
            else
            {
                review.artifacts = std::move(*result);
                if (!review.reference.empty())
                {
                    const auto    path = review.artifacts->directory / ("reference" + review.reference_extension);
                    std::ofstream output(path, std::ios::binary);
                    output.write(reinterpret_cast<const char *>(review.reference.data()), review.reference.size());
                    output.close();
                    if (output && review.reference_image)
                    {
                        take(review.reference_image->set_source(path.string()));
                    }
                }
                for (const auto &[label, view] : {
                         std::pair {"修改前", &review.artifacts->before},
                         std::pair {"候选后", &review.artifacts->after }
                })
                {
                    DiagnosticSnapshot snapshot;
                    snapshot.window                  = WindowId(view->at("window").get<u64>());
                    snapshot.scene                   = view->at("scene").get<u64>();
                    snapshot.frame.submitted         = view->at("frame").get<u64>();
                    snapshot.layout_evidence_partial = view->at("layout_partial").get<bool>();
                    snapshot.nodes                   = view->at("nodes").get<std::vector<DiagnosticNode>>();
                    const auto measured              = analyze_layout(snapshot);
                    review.tree_diff +=
                        str("\n本地布局规则 · ") + label + (measured.partial ? " · 证据不完整\n" : "\n");
                    for (const auto &issue : measured.issues)
                    {
                        review.tree_diff += issue.detail + "\n";
                    }
                }
                review.phase   = "ready";
                review.message = "同条件前后预览已完成。应用到草稿不会保存文件。";
                for (const auto &change : review.changes)
                {
                    bool covered = false;
                    for (const auto &node : review.artifacts->after.at("nodes"))
                    {
                        const auto file = node.at("origin").at("source").value("file", str {});
                        covered |= file == change.name;
                    }
                    if (!covered)
                    {
                        review.message += " " + change.name + " 当前场景未覆盖。";
                    }
                }
                std::map<str, Json> old_nodes, new_nodes;
                std::set<str>       ambiguous;
                auto                collect = [&ambiguous](const Json &view, auto &nodes)
                {
                    std::map<u64, str> paths;
                    for (const auto &item : view.at("nodes"))
                    {
                        const auto &origin = item.at("origin");
                        const auto  name   = origin.value("name", str {});
                        const auto  parent = item.value("parent", u64 {});
                        const auto  key    = paths[parent] + "/" + origin.value("type", str {}) + " " + name;
                        paths[item.value("id", u64 {})] = key;
                        if (!name.empty())
                        {
                            if (nodes.contains(key) || ambiguous.contains(key))
                            {
                                nodes.erase(key);
                                ambiguous.insert(key); // Ambiguous dynamic siblings are not matched.
                            }
                            else
                            {
                                nodes[key] = item;
                            }
                        }
                    }
                };
                collect(review.artifacts->before, old_nodes);
                collect(review.artifacts->after, new_nodes);
                for (const auto &key : ambiguous)
                {
                    old_nodes.erase(key);
                    new_nodes.erase(key);
                    review.tree_diff += "重复实例路径待人工核对：" + key + "\n";
                }
                for (const auto &[name, node] : old_nodes)
                {
                    if (!new_nodes.contains(name))
                    {
                        review.tree_diff += "- " + name + "\n";
                    }
                    else if (node.at("layout") != new_nodes[name].at("layout") ||
                             node.at("style") != new_nodes[name].at("style"))
                    {
                        review.tree_diff += "~ " + name + " 布局／属性变化\n  前: " + node.at("layout").dump() +
                                            "\n  后: " + new_nodes[name].at("layout").dump() + "\n";
                    }
                }
                for (const auto &[name, node] : new_nodes)
                {
                    if (!old_nodes.contains(name))
                    {
                        review.tree_diff += "+ " + name + "\n";
                    }
                }
                review.tree_diff += "匿名／动态节点按源码范围核对，不推断稳定实例身份。\n";
                if (review.before_image)
                {
                    take(review.before_image->set_source(
                        (review.artifacts->directory / "before-view/canvas.png").string()));
                }
                if (review.after_image)
                {
                    take(review.after_image->set_source(
                        (review.artifacts->directory / "after-view/canvas.png").string()));
                }
                if (review.tree)
                {
                    take(review.tree->set_text(review.tree_diff));
                }
            }
        }
        if (!review.group && review.phase != "expired" && review.phase != "discarded")
        {
            bool current = true;
            if (SteadyClock::now() - review.checked_at > 400ms)
            {
                review.checked_at = SteadyClock::now();
                current           = candidate_current(review);
                if (review.artifacts)
                {
                    for (const auto &[path, observed] : review.artifacts->dependencies)
                    {
                        const auto now = observe_file(Path {path.native()});
                        current &= now && same_file_observation(observed, *now);
                    }
                }
            }
            if (!current)
            {
                review.phase   = "expired";
                review.message = "文档、页面或依赖已变化，请重新审阅；用户草稿已保留。";
                if (review.scope)
                {
                    review.scope->request_stop();
                }
            }
        }
        if (review.saving_task && review.saving_task->state() != TaskState::Pending &&
            review.saving_task->state() != TaskState::Running)
        {
            auto result = review.saving_task->take_result();
            review.saving_task.reset();

            for (const auto &[id, read_only] : review.frozen_editors)
            {
                if (tabs.contains(id))
                {
                    take(tabs.at(id).editor->set_read_only(read_only));
                }
            }
            review.frozen_editors.clear();
            bool accepted = result && !result->contains("error");
            str  details;
            for (auto &change : review.changes)
            {
                auto       file     = std::ranges::find(index.files, change.name, &File::name);
                const bool verified = result && result->contains("members") &&
                                      result->at("members").contains(change.name) &&
                                      result->at("members").at(change.name).value("verified", false);
                if (!verified || file == index.files.end() || file->session.document() != change.document ||
                    change.document->revision() != change.revision)
                {
                    accepted = false;
                    details += change.name + "：未确认，草稿保留；\n";
                    continue;
                }
                const auto status =
                    file->session.accept_saved(Path {(root / fs::u8path(change.name)).native()}, change.revision);
                if (!status)
                {
                    accepted = false;
                    details += change.name + "：" + status.error().message + "；\n";
                    continue;
                }
                const auto &member = result->at("members").at(change.name);
                details += change.name + (member.value("durable", false) ? "：已发布并核对；\n"
                                                                         : "：当前磁盘字节已核对，持久化未确认；\n");
                change.revision  = change.document->revision();
                file->draft_base = Crypto::hex_encode(
                    take(Crypto::sha256({reinterpret_cast<const u8 *>(change.after.data()), change.after.size()})));
                const auto id = size_t(file - index.files.begin());
                if (tabs.contains(id))
                {
                    mark_baseline(id);
                }
            }
            review.phase   = accepted ? "saved" : "save-failed";
            review.message = (accepted ? "整组已保存，缓冲及撤销历史保留。\n"
                                       : "保存未全部确认；已核对项接纳基线，其余草稿保留。\n") +
                             details;
            if (!accepted)
            {
                review.message += result ? result->value("error", "结果未确认") : result.error().message;
            }
            schedule_checkpoint(true);
            update_buttons();
            take(review.save->set_text("确认写盘"));
            review.save_confirmed = false;
            review.saving         = false;
            take(body->set_enabled(review.body_enabled));
        }
        if (review.dialog)
        {
            auto        layout = review.dialog->layout();
            const float width  = std::min(980.f, window.statistics().size.x - 32.f);
            if (layout.width != width)
            {
                layout.width = width;
                take(review.dialog->set_layout(layout));
            }
        }
        if (review.images)
        {
            const bool narrow = window.statistics().size.x < 1000;
            if (review.narrow != narrow)
            {
                review.narrow         = narrow;
                auto           layout = review.images->layout();
                const unsigned offset = review.reference_image ? 1 : 0;
                layout.height         = narrow ? (offset ? 360 : 240) : 190;
                take(review.images->set_layout(layout));
                take(review.images->set_grid_columns(
                    narrow   ? std::vector<GridTrack> {GridTrack::star()}
                    : offset ? std::vector<GridTrack> {GridTrack::star(), GridTrack::star(), GridTrack::star()}
                             : std::vector<GridTrack> {GridTrack::star(), GridTrack::star()}));
                auto before_panel = review.before_panel;
                auto after_panel  = review.after_panel;
                auto first = before_panel->layout(), second = after_panel->layout();
                first.row     = narrow ? offset : 0;
                first.column  = narrow ? 0 : offset;
                second.row    = narrow ? offset + 1 : 0;
                second.column = narrow ? 0 : offset + 1;
                take(before_panel->set_layout(first));
                take(after_panel->set_layout(second));
                for (auto *image : {review.before_image, review.after_image, review.reference_image})
                {
                    if (!image)
                    {
                        continue;
                    }
                    auto image_layout       = image->layout();
                    image_layout.height     = narrow ? 92 : 155;
                    image_layout.max_height = narrow ? 92 : 155;
                    take(image->set_layout(image_layout));
                }
            }
        }
        if (review.status)
        {
            take(
                review.status->set_text(review.message.empty() ? "正在准备冻结场景，工作台仍可编辑…" : review.message));
        }
        if (review.apply)
        {
            take(review.apply->set_enabled(review.phase == "ready"));
        }
        if (review.save)
        {
            take(review.save->set_enabled(review.group && review.group->applied() && !review.saving &&
                                          review.phase != "saved"));
        }
    }

    void Workbench::show_candidate()
    {
        if (!candidate_review)
        {
            return;
        }
        auto &review = *candidate_review;
        if (!review.dialog)
        {
            review.dialog = add<FormFlyout>(*body, {});
            take(review.dialog->set_title("审阅助手候选 · 本地实测与模型建议"));
            take(review.dialog->set_automation_id("CandidateReview"));
            take(review.dialog->set_apply_text("关闭"));
            take(review.dialog->set_cancel_text("返回编辑"));
            take(review.dialog->set_options({.mode               = OverlayMode::Popup,
                                             .placement          = OverlayPlacement::Centered,
                                             .focus              = false,
                                             .dismiss_on_outside = false}));
            take(review.dialog->set_layout({.width = 980, .padding = 20, .max_width = 1100, .max_height = 850}));
            take(review.dialog->set_style(
                {.foreground = colors.text, .background = colors.surface, .border = colors.border, .font_size = 14}));
            auto &content        = review.dialog->body();
            auto  content_layout = content.layout();
            content_layout.gap   = 10;
            take(content.set_layout(content_layout));
            take(content.set_vertical_scrollbar(ScrollBarVisibility::Visible));
            review.status = add<TextBlock>(content, {});
            review.status->set_wrap(true);
            label(content,
                  "模型建议需人工核对；下方渲染及布局诊断为本地实测。其他尺寸和设计数据请用场景画板复验。",
                  colors.secondary_text)
                ->set_wrap(true);
            take(review.status->set_automation_id("CandidateStatus"));
            auto *images          = add<Container>(content, {.height = 190, .gap = 10}, Flow::Grid);
            review.images         = images;
            const unsigned offset = review.reference.empty() ? 0 : 1;
            take(images->set_grid_columns(
                offset ? std::vector<GridTrack> {GridTrack::star(), GridTrack::star(), GridTrack::star()}
                       : std::vector<GridTrack> {GridTrack::star(), GridTrack::star()}));
            if (offset)
            {
                review.reference_panel = add<Container>(*images, {.gap = 4, .flex = 1, .column = 0});
                label(*review.reference_panel, "本轮显式附带的参考图", colors.secondary_text);
                review.reference_image =
                    add<ImageView>(*review.reference_panel, {.height = 155, .min_height = 0, .max_height = 155});
                take(review.reference_image->set_automation_id("CandidateReference"));
            }
            for (bool after : {false, true})
            {
                auto *panel = add<Container>(*images, {.gap = 4, .flex = 1, .column = offset + (after ? 1u : 0u)});
                if (after)
                {
                    review.after_panel = panel;
                }
                else
                {
                    review.before_panel = panel;
                }
                label(*panel, after ? "候选后" : "修改前（含未保存稿）", colors.secondary_text);
                auto *image = add<ImageView>(*panel, {.height = 155, .min_height = 0, .max_height = 155});
                take(image->set_automation_id(after ? "CandidateAfter" : "CandidateBefore"));
                if (after)
                {
                    review.after_image = image;
                }
                else
                {
                    review.before_image = image;
                }
            }
            review.source = add<TextArea>(content, {.height = 130, .padding = 10});
            take(review.source->set_text(review.diff));
            take(review.source->set_read_only(true));
            take(review.source->select({0, 0}));
            take(review.source->set_automation_id("CandidateSourceDiff"));
            review.tree = add<TextArea>(content, {.height = 100, .padding = 10});
            take(review.tree->set_read_only(true));
            take(review.tree->set_text(review.tree_diff));
            take(review.tree->set_automation_id("CandidateTreeDiff"));
            auto *actions  = add<Container>(content, {.gap = 8}, Flow::Wrap);
            review.discard = add<Button>(*actions,
                                         {
                                             .height  = 34,
                                             .padding = {10, 4}
            },
                                         "拒绝候选");
            review.apply   = add<Button>(*actions,
                                         {
                                             .height  = 34,
                                             .padding = {10, 4}
            },
                                         "应用到草稿");
            review.save    = add<Button>(*actions,
                                         {
                                             .height  = 34,
                                             .padding = {10, 4}
            },
                                         "确认写盘");
            for (auto *button : {review.discard, review.apply, review.save})
            {
                take(apply_fluent_button(*button, colors));
            }
            take(review.discard->set_automation_id("RejectCandidate"));
            take(review.apply->set_automation_id("ApplyCandidate"));
            take(review.save->set_automation_id("SaveCandidate"));
            take(links.add(review.discard->clicked.connect(
                [this, id = review.id]
                {
                    if (!candidate_review || candidate_review->id != id || candidate_review->group)
                    {
                        return;
                    }
                    candidate_review->phase   = "discarded";
                    candidate_review->message = "已拒绝，草稿和磁盘未修改。";
                    candidate_review->scope->request_stop();
                    candidate_review->artifacts.reset();
                    candidate_review->dialog->close();
                })));
            take(links.add(review.apply->clicked.connect(
                [this, id = review.id]
                {
                    pending.push_back(
                        [this, id]
                        {
                            if (!candidate_review || candidate_review->id != id)
                            {
                                return;
                            }
                            apply_candidate();
                        });
                })));
            take(links.add(review.save->clicked.connect(
                [this, id = review.id]
                {
                    pending.push_back(
                        [this, id]
                        {
                            if (!candidate_review || candidate_review->id != id)
                            {
                                return;
                            }
                            save_candidate();
                        });
                })));
            take(links.add(review.dialog->submit_requested.connect(
                [this, id = review.id](u64 request)
                {
                    if (candidate_review && candidate_review->id == id)
                    {
                        take(candidate_review->dialog->complete(request, ""));
                    }
                })));
            take(links.add(review.dialog->closed.connect(
                [this, id = review.id]
                {
                    if (!candidate_review || candidate_review->id != id)
                    {
                        return;
                    }
                    candidate_review->save_confirmed = false;
                    take(candidate_review->save->set_text("确认写盘"));
                    if (candidate_review->group)
                    {
                        return;
                    }
                    candidate_review->phase   = "discarded";
                    candidate_review->message = "已关闭审阅，候选已取消；草稿及磁盘未修改。";
                    candidate_review->scope->request_stop();
                    candidate_review->artifacts.reset();
                    take(candidate_review->before_image->set_source(""));
                    take(candidate_review->after_image->set_source(""));
                })));
        }
        if (review.artifacts)
        {
            if (review.reference_image && !review.reference.empty())
            {
                take(review.reference_image->set_source(
                    (review.artifacts->directory / ("reference" + review.reference_extension)).string()));
            }
            take(review.before_image->set_source((review.artifacts->directory / "before-view/canvas.png").string()));
            take(review.after_image->set_source((review.artifacts->directory / "after-view/canvas.png").string()));
            take(review.tree->set_text(review.tree_diff));
        }
        poll_candidate();
        take(review.dialog->open_from(*popup_anchor));
    }

    void Workbench::apply_candidate()
    try
    {
        if (!candidate_review || candidate_review->phase != "ready")
        {
            return;
        }
        poll_candidate();
        auto &review = *candidate_review;
        if (review.phase != "ready" || !candidate_current(review) || window.has_text_composition())
        {
            return;
        }
        for (const auto &[path, observation] : review.artifacts->dependencies)
        {
            auto now = observe_file(Path {path.native()});
            if (!now || !same_file_observation(observation, *now))
            {
                review.phase   = "expired";
                review.message = "依赖已变化，请重新审阅";
                return;
            }
        }
        for (const auto &change : review.changes)
        {
            if (change.disk_absent)
            {
                continue;
            }
            const auto  file    = std::ranges::find(index.files, change.name, &File::name);
            const auto &session = file == index.files.end() ? review.unopened.at(change.name) : file->session;
            auto        status  = session.check_saved();
            if (!status ||
                take(read_ui_source_file(*session.path())).text != review.artifacts->disk.at(change.name).get<str>())
            {
                review.phase   = "expired";
                review.message = "磁盘基线已变化，请重新审阅";
                return;
            }
        }
        std::vector<UiSourceBatchEdit> edits;
        for (auto &change : review.changes)
        {
            if (change.disk_absent && fs::exists(root / fs::u8path(change.name)))
            {
                review.phase   = "expired";
                review.message = "新建目标已出现，请重新审阅";
                return;
            }
            if (change.document->revision() != change.revision)
            {
                review.phase = "expired";
                return;
            }
            edits.push_back(
                {change.document, change.revision, {{{0, change.before.size()}, change.before, change.after}}});
        }
        std::vector<File> new_files;
        for (const auto &change : review.changes)
        {
            if (std::ranges::find(index.files, change.name, &File::name) == index.files.end())
            {
                new_files.push_back({change.name, review.unopened.contains(change.name)
                                                      ? review.unopened.at(change.name)
                                                      : NativeDesigner::SourceFile(change.document)});
            }
        }
        for (const auto &[name, text] : review.artifacts->gui_dependencies)
        {
            if (std::ranges::find(index.files, name, &File::name) != index.files.end() ||
                std::ranges::find(new_files, name, &File::name) != new_files.end())
            {
                continue;
            }
            auto file = take(NativeDesigner::SourceFile::open(take(StudioProfile::local(root, fs::u8path(name)))));
            if (file.document()->text() != text)
            {
                throw std::runtime_error("导入依赖已变化：" + name);
            }
            new_files.push_back({name, std::move(file)});
        }
        if (index.files.size() + new_files.size() > 65)
        {
            review.message = "GUI文件数超过65，未应用";
            return;
        }
        index.files.reserve(index.files.size() + new_files.size());
        auto group = UiSourceBuffer::apply_group(edits);
        if (!group)
        {
            review.message = group.error().message;
            return;
        }
        review.group = std::move(*group);
        for (auto &file : new_files)
        {
            index.files.push_back(std::move(file));
        }
        for (auto &change : review.changes)
        {
            auto found = std::ranges::find(index.files, change.name, &File::name);
            if (found == index.files.end())
            {
                index.files.push_back({change.name, NativeDesigner::SourceFile(change.document)});
                found = std::prev(index.files.end());
            }
            found->draft_base = change.disk_absent
                                    ? str {}
                                    : Crypto::hex_encode(take(Crypto::sha256(
                                          {reinterpret_cast<const u8 *>(
                                               review.artifacts->disk.at(change.name).get_ref<const str &>().data()),
                                           review.artifacts->disk.at(change.name).get_ref<const str &>().size()})));
            if (change.created)
            {
                found->created_by   = review.group;
                found->draft_absent = false;
            }
            change.revision = change.document->revision();
        }
        auto documents = std::vector<std::weak_ptr<UiSourceBuffer>> {};
        for (const auto &change : review.changes)
        {
            documents.push_back(change.document);
        }
        review.group->set_history_guard(
            [this, life = std::weak_ptr(assistant_life), documents]() -> Status
            {
                if (life.expired())
                {
                    return std::unexpected(Error {ErrorKind::Conflict, "studio.review", 0, "工作台已关闭"});
                }
                if ((candidate_review && candidate_review->saving) || window.has_text_composition())
                {
                    return std::unexpected(Error {ErrorKind::Conflict, "studio.review", 0, "请先完成输入法组合或保存"});
                }
                return {};
            });
        review.phase   = "applied";
        review.message = "已整组应用到草稿，尚未写盘。可从参与文档撤销／重做。";
        sync_candidate_documents();
        schedule_checkpoint(true);
        review.dialog->close();
    }

    catch (const std::exception &error)
    {
        if (candidate_review)
        {
            candidate_review->message = error.what();
        }
    }

    void Workbench::sync_candidate_documents()
    {
        bool changed  = candidate_review && candidate_review->phase == "applied";
        bool retarget = false;
        for (size_t id = 0; id < index.files.size(); ++id)
        {
            auto &file = index.files[id];
            if (file.presence_seen != file.present())
            {
                file.presence_seen = file.present();
                retarget |= !file.present();
                changed = true;
                if (tabs.contains(id))
                {
                    if (file.present())
                    {
                        take(workspace->show(tabs.at(id).item->key()));
                    }
                    else
                    {
                        take(workspace->hide("main", {tabs.at(id).item->key()}));
                    }
                }
            }
            if (tabs.contains(id) && !file.image && file.editor_revision != file.session.document()->revision())
            {
                if (!tabs.at(id).editor->buffer().preedit())
                {
                    take(tabs.at(id).editor->synchronize_document());
                    file.editor_revision = file.session.document()->revision();
                }
                changed = true;
            }
        }
        if (!changed)
        {
            return;
        }
        if (active && !index.files[*active].present())
        {
            for (const auto &[id, tab] : tabs)
            {
                if (index.files[id].present())
                {
                    open(id);
                    retarget = true;
                    break;
                }
            }
        }
        index.relink_imports();
        index.rebuild();
        refresh_files();
        design_file.reset();
        if (active)
        {
            outline_for(*active);
        }
        update_buttons();
        schedule_checkpoint();
        if (retarget && preview && preview->editing && *preview->editing && active &&
            preview->page != index.files[*active].name)
        {
            preview_retarget = true;
        }
        preview_changed();
        if (candidate_review && candidate_review->phase == "applied")
        {
            candidate_review->phase = "draft";
        }
    }

    void Workbench::save_candidate()
    {
        if (!candidate_review || !candidate_review->group)
        {
            return;
        }
        auto &review = *candidate_review;
        if (review.saving || !review.group->applied() || !review.artifacts || window.has_text_composition())
        {
            return;
        }
        for (const auto &change : review.changes)
        {
            auto file = std::ranges::find(index.files, change.name, &File::name);
            if (file == index.files.end() || !file->present() || file->session.document() != change.document ||
                change.document->revision() != change.revision || change.document->text() != change.after)
            {
                review.save_confirmed = false;
                take(review.save->set_text("确认写盘"));
                review.message = "应用后文档已继续编辑、回放或重载，不能使用旧保存审批；请重新审阅。";
                return;
            }
        }
        if (!review.save_confirmed)
        {
            review.message = "即将保存本次整组草稿。已有文件最后核对与原子替换之间仍可能发生外部写入竞态；新文件保证无"
                             "覆盖。再次点击“确认覆盖并保存”执行。";
            take(review.save->set_text("确认覆盖并保存"));
            review.save_confirmed = true;
            return;
        }
        Json request {
            {"root",   root.string()         },
            {"before", review.artifacts->disk},
            {"after",  Json::object()        }
        };
        for (const auto &change : review.changes)
        {
            request["after"][change.name] = change.after;
        }
        const auto    path = review.artifacts->directory / "save.json";
        std::ofstream stream(path, std::ios::binary);
        stream << request.dump();
        stream.close();
        if (!stream)
        {
            review.message = "无法准备保存，草稿保持";
            return;
        }
        auto options = project_command({});
        if (options.arguments.empty())
        {
            review.message = "保存工具不可用";
            return;
        }
        options.arguments.back() = (Path {options.arguments.back()}.parent() / "candidate_save.py").path();
        options.arguments.push_back(path.string());
        const auto result_path = review.artifacts->directory / "save-result.json";
        options.arguments.push_back(result_path.string());
        for (const auto &change : review.changes)
        {
            const auto file = std::ranges::find(index.files, change.name, &File::name);
            const auto id   = size_t(file - index.files.begin());
            if (tabs.contains(id))
            {
                auto *editor              = tabs.at(id).editor;
                review.frozen_editors[id] = editor->read_only();
                take(editor->set_read_only(true));
            }
        }
        review.body_enabled = body->enabled();
        take(body->set_enabled(false));
        review.saving  = true;
        review.message = "正在确认保存，参与文档暂时只读…";
        auto submitted = review.scope->submit(
            [options = std::move(options), owner = review.artifacts, result_path](
                TaskContext &ctx) mutable -> Result<Json>
            {
                auto result = run_tool(std::move(options), "保存候选", ctx.stop.stop_token());
                if (!result)
                {
                    return std::unexpected(result.error());
                }
                std::ifstream stream(result_path, std::ios::binary | std::ios::ate);
                if (!stream || stream.tellg() > 1024 * 1024)
                {
                    throw std::runtime_error("保存结果缺失或超过1MiB");
                }
                stream.seekg(0);
                return Json::parse(stream);
            });
        if (submitted)
        {
            review.saving_task = std::move(*submitted);
        }
        else
        {
            review.saving = false;
            take(body->set_enabled(review.body_enabled));
            for (const auto &[id, read_only] : review.frozen_editors)
            {
                if (tabs.contains(id))
                {
                    take(tabs.at(id).editor->set_read_only(read_only));
                }
            }
            review.frozen_editors.clear();
            review.message = submitted.error().message;
        }
    }
} // namespace StudioProject
