#include "canvas_session.hpp"
#include "project_path.hpp"
#include "session_edit.hpp"
#include <fstream>
#include <iostream>
#include <algorithm>

using namespace StudioUi;
using namespace Simple::NativeDesigner;
namespace fs = std::filesystem;

StudioPreview::CanvasSession::CanvasSession(Application &app, UiHost &page, const fs::path &snapshot, bool dark)
    : window_(app.window()), app_(app), page_(page), snapshot_(snapshot), colors_(fluent_palette(dark))
{
    page_.set_focusable(true);
    take(links_.add(window_.design_input.connect(
        [this](const PreviewInput &input)
        {
            if (input.event.kind == InputEvent::Kind::Move)
            {
                move_ = input;
                return;
            }
            if (move_)
            {
                std::cout << "INPUT " << StudioCanvas::Json(*move_).dump() << '\n';
                move_.reset();
            }
            std::cout << "INPUT " << StudioCanvas::Json(input).dump() << std::endl;
        })));
    for (const auto &[key, action] : std::vector<std::pair<str, str>> {
             {"Ctrl+S",   "save"      },
             {"F7",       "run"       },
             {"Shift+F7", "stop"      },
             {"Ctrl+Z",   "undo"      },
             {"Ctrl+Y",   "redo"      },
             {"F6",       "focus-next"}
    })
    {
        take(links_.add(window_.register_shortcut(
            take(KeyGesture::parse(key)),
            [action]
            {
                std::cout << "ACTION " << action << std::endl;
            },
            ShortcutPhase::BeforeControls)));
    }
}

void StudioPreview::CanvasSession::notify(str text)
{
    std::ranges::replace(text, '\n', ' ');
    std::cout << "NOTE " << text << std::endl;
}

void StudioPreview::CanvasSession::mode(bool value)
{
    if (value == running_)
    {
        return;
    }
    if (window_.has_text_composition())
    {
        notify("请先完成输入法组合");
        return;
    }
    if (changing_mode)
    {
        if (auto changed = changing_mode(value); !changed)
        {
            notify(changed.error().message);
            return;
        }
    }
    running_ = value;
    picking_ = false;
    take(window_.set_design_mode(!running_));
    std::cout << "MODE " << (running_ ? "run" : "edit") << std::endl;
    window_.request_redraw();
}

void StudioPreview::CanvasSession::loaded(const UiDocument &document)
{
    document_     = document;
    rebuild_      = true;
    loaded_frame_ = window_.statistics().submitted;
    take(window_.set_preview_scope(
        page_.id(), {.foreground = colors_.text, .border = colors_.border, .accent = colors_.focus, .font_size = 14}));
    take(window_.set_design_mode(!running_ || picking_));
    take(window_.publish_preview_version(++revision_, document.dependency_generation()));
}

Result<bool> StudioPreview::CanvasSession::refresh_properties(const UiDocument &candidate, bool apply)
{
    const auto types   = TypeDB::instance().snapshot();
    auto       buffers = [&](const UiDocument &document)
    {
        std::map<str, std::shared_ptr<UiSourceBuffer>> result;
        for (const auto &part : document.source_snapshots())
        {
            auto relative = fs::u8path(Path {part->file}.path()).lexically_relative(snapshot_);
            if (!relative.empty() && (*relative.begin() == "next" || *relative.begin() == "validation"))
            {
                relative = relative.lexically_relative(*relative.begin());
            }
            result.emplace(StudioProject::project_path(relative), take(UiSourceBuffer::create(part->text, part->file)));
        }
        return result;
    };
    auto before = buffers(*document_);
    auto after  = buffers(candidate);
    if (before.size() != after.size())
    {
        return false;
    }

    struct Change
    {
        str    file, property;
        size_t node;
        Any    value;
    };

    std::vector<Change> changes;
    for (const auto &[file, old] : before)
    {
        if (!after.contains(file))
        {
            return false;
        }
        const auto &next = after.at(file);
        if (old->snapshot()->digest == next->snapshot()->digest)
        {
            continue;
        }
        const auto previous = old->snapshot(), replacement = next->snapshot();
        if (previous->nodes.size() != replacement->nodes.size() || !StudioSession::same_structure(*old, *next))
        {
            return false;
        }
        for (size_t i = 0; i < previous->nodes.size(); ++i)
        {
            const auto &a = previous->nodes[i], &b = replacement->nodes[i];
            if (a.parent != b.parent || a.type != b.type || a.name != b.name || a.component != b.component ||
                a.dynamic != b.dynamic)
            {
                return false;
            }
            std::map<str, str> old_values, new_values;
            for (const auto &field : a.properties)
            {
                old_values[field.name] = previous->text.substr(field.value.begin, field.value.end - field.value.begin);
            }
            for (const auto &field : b.properties)
            {
                new_values[field.name] =
                    replacement->text.substr(field.value.begin, field.value.end - field.value.begin);
            }
            unsigned count {};
            for (const auto &[name, value] : old_values)
            {
                if (new_values.contains(name))
                {
                    continue;
                }
                auto catalog = describe_ui_control(types, b.type);
                if (!catalog)
                {
                    return false;
                }
                auto property = std::ranges::find(catalog->properties, name, &UiPropertyInfo::name);
                if (++count > 1 || a.dynamic || property == catalog->properties.end() ||
                    property->kind == UiPropertyKind::Styled || !property->default_value)
                {
                    return false;
                }
                changes.push_back({file, name, b.id, *property->default_value});
            }
            for (const auto &[name, text] : new_values)
            {
                if (old_values.contains(name) && old_values.at(name) == text)
                {
                    continue;
                }
                if (++count > 1 || a.dynamic)
                {
                    return false;
                }
                auto value = next->read_literal(types, next->revision(), b.id, name);
                if (!value)
                {
                    return false;
                }
                changes.push_back({file, name, b.id, std::move(*value)});
            }
        }
    }
    for (const auto &change : changes)
    {
        for (auto &target : targets_)
        {
            if (target.file != change.file || target.node != change.node)
            {
                continue;
            }
            auto *control = window_.find(target.live);
            if (!control)
            {
                return std::unexpected(Error {ErrorKind::Stale, "studio.session", 0, "运行元素已退役"});
            }
            auto catalog =
                describe_ui_control(types, after.at(change.file)->snapshot()->nodes.at(change.node - 1).type);
            if (!catalog)
            {
                return std::unexpected(catalog.error());
            }
            auto property = std::ranges::find(catalog->properties, change.property, &UiPropertyInfo::name);
            if (property == catalog->properties.end())
            {
                return false;
            }
            if (!property->writable)
            {
                return false;
            }
            if (apply)
            {
                if (auto written = property->write(*control, change.value); !written)
                {
                    return std::unexpected(written.error());
                }
            }
        }
    }
    if (!apply)
    {
        return true;
    }
    for (auto &target : targets_)
    {
        if (after.contains(target.file))
        {
            target.document = after.at(target.file);
        }
    }
    document_ = candidate;

    take(window_.publish_preview_version(++revision_, candidate.dependency_generation()));
    window_.request_redraw();
    return true;
}

void StudioPreview::CanvasSession::sample()
{
    const auto submitted = window_.statistics().submitted;
    if (!document_ || submitted <= loaded_frame_ || window_.preview_stamp().revision != revision_ ||
        (!rebuild_ && submitted == sampled_frame_))
    {
        return;
    }
    auto sample = window_.inspect({.max_nodes               = 4096,
                                   .max_depth               = 128,
                                   .max_bytes               = 4 * 1024 * 1024,
                                   .max_style_contributions = 0,
                                   .layout_evidence         = true});
    if (!sample || sample->truncated || sample->nodes.empty() || !sample->nodes.front().has_layout)
    {
        return;
    }
    const auto page = std::ranges::find(sample->nodes, page_.id(), &DiagnosticNode::id);
    if (page == sample->nodes.end() || !page->has_layout)
    {
        return;
    }
    if (rebuild_)
    {
        targets_.clear();
        std::map<u64, std::shared_ptr<UiSourceBuffer>> buffers;
        for (const auto &source : document_->source_snapshots())
        {
            buffers.emplace(source->identity, take(UiSourceBuffer::create(source->text, source->file)));
        }
        for (const auto &view : sample->nodes)
        {
            auto buffer = buffers.find(view.origin.source_identity);
            if (buffer == buffers.end())
            {
                continue;
            }
            auto source = buffer->second->snapshot();
            auto node   = std::ranges::find(source->nodes, view.origin.source_begin,
                                            [](const auto &n)
                                            {
                                              return n.declaration.begin;
                                            });
            if (node == source->nodes.end() || node->declaration.end != view.origin.source_end)
            {
                continue;
            }
            auto relative = fs::u8path(Path {source->file}.path()).lexically_relative(snapshot_);
            if (!relative.empty() && (*relative.begin() == "next" || *relative.begin() == "validation"))
            {
                relative = relative.lexically_relative(*relative.begin());
            }
            targets_.push_back({buffer->second, view.id, node->id, StudioProject::project_path(relative)});
        }
        rebuild_ = false;
    }
    StudioCanvas::Frame frame;
    frame.version        = source_version_;
    frame.submitted      = sample->frame.submitted;
    frame.scene          = sample->scene;
    frame.window         = sample->window;
    frame.layout_partial = sample->layout_evidence_partial;
    frame.stamp          = window_.preview_stamp();
    frame.running        = running_;
    frame.picking        = picking_;
    // Geometry stays in worker dp; Studio applies viewport scale and translation.
    if (auto native = window_.native_window())
    {
        auto size  = native->size();
        frame.size = {float(size.x), float(size.y)};
    }
    for (const auto &source : document_->source_snapshots())
    {
        auto relative = fs::u8path(Path {source->file}.path()).lexically_relative(snapshot_);
        if (!relative.empty() && (*relative.begin() == "next" || *relative.begin() == "validation"))
        {
            relative = relative.lexically_relative(*relative.begin());
        }
        frame.sources[StudioProject::project_path(relative)] = source->digest;
    }
    for (auto &view : sample->nodes)
    {
        StudioCanvas::Node node;
        node.view   = std::move(view);
        auto target = std::ranges::find(targets_, node.view.id, &Target::live);
        if (target != targets_.end())
        {
            auto        source             = target->document->snapshot();
            const auto &declaration        = source->nodes.at(target->node - 1);
            node.view.origin.source.file   = target->file;
            node.view.origin.source_begin  = declaration.declaration.begin;
            node.view.origin.source_end    = declaration.declaration.end;
            node.view.origin.source_digest = source->digest;
        }
        const auto source_path = [&](UiSourceLocation &location)
        {
            if (location.file.empty())
            {
                return;
            }
            auto relative = fs::u8path(Path {location.file}.path()).lexically_relative(snapshot_);
            if (!relative.empty() && (*relative.begin() == "next" || *relative.begin() == "validation"))
            {
                relative = relative.lexically_relative(*relative.begin());
            }
            const auto key = StudioProject::project_path(relative);
            if (frame.sources.contains(key))
            {
                location.file = key;
            }
        };
        for (auto &property : node.view.properties)
        {
            source_path(property.declaration);
        }
        for (auto &binding : node.view.bindings)
        {
            source_path(binding.source);
        }
        for (auto &origin : node.view.style_origins)
        {
            source_path(origin.source);
        }
        auto layout = window_.preview_layout(node.view.id);
        if (layout)
        {
            node.geometry = std::move(*layout);
        }
        if (auto *control = window_.find(node.view.id))
        {
            if (auto container = dynamic_cast<Container *>(control))
            {
                node.columns.assign(container->grid_columns().begin(), container->grid_columns().end());
                node.rows.assign(container->grid_rows().begin(), container->grid_rows().end());
            }
            if (auto catalog = describe_ui_control(TypeDB::instance().snapshot(), node.view.origin.type))
            {
                for (const auto &property : catalog->properties)
                {
                    if (!(dynamic_cast<PasswordBox *>(control) && property.name == "Text"))
                    {
                        if (auto value = property.read(*control))
                        {
                            if (auto literal = source_literal(*value))
                            {
                                node.values.emplace(property.name, *literal);
                            }
                        }
                    }
                }
            }
        }
        frame.nodes.push_back(std::move(node));
    }
    const auto name           = "frame-" + std::to_string(++serial_) + ".json";
    size_t     evidence_bytes = 0;
    for (auto &node : frame.nodes)
    {
        if (node.view.measured)
        {
            const auto bytes = StudioCanvas::Json(*node.view.measured).dump().size();
            if (bytes + evidence_bytes > 512 * 1024)
            {
                node.view.measured.reset();
                frame.layout_partial = true;
            }
            else
            {
                evidence_bytes += bytes;
            }
        }
    }
    StudioCanvas::publish(snapshot_, name, frame);
    sampled_frame_ = submitted;
    std::cout << "FRAME " << serial_ << std::endl;
}

void StudioPreview::CanvasSession::update()
{
    for (auto &action : std::exchange(pending_, {}))
    {
        action();
    }
    if (move_)
    {
        std::cout << "INPUT " << StudioCanvas::Json(*move_).dump() << std::endl;
        move_.reset();
    }
    const auto started = SteadyClock::now();
    u64        batch {};
    for (; batch < 64;)
    {
        if (batch && SteadyClock::now() - started >= std::chrono::milliseconds(2))
        {
            break;
        }
        const auto path = snapshot_ / ("command-" + std::to_string(command_ + 1) + ".json");
        if (!fs::exists(path))
        {
            break;
        }
        auto message = StudioCanvas::consume(path, &command_ack_.bytes);
        ++command_;
        ++batch;
        const auto op = message.at("op").get<str>();
        if (op == "input")
        {
            using namespace Platform;
            const auto input = message.at("event").get<InputEvent>();
            ++command_ack_.inputs.at(size_t(input.kind));
            auto dispatch = [this](const Event &event)
            {
                auto result = window_.dispatch_external(event);
                if (!result)
                {
                    window_.reset_external_input();
                    notify("画布输入未接纳：" + result.error().message);
                }
                return bool(result);
            };
            std::optional<Event> event;
            switch (input.kind)
            {
            case InputEvent::Kind::Cancel:
                window_.reset_external_input();
                break;
            case InputEvent::Kind::Focus:
                (void)window_.native_window()->focus();
                event = event::FocusChanged {0, true};
                break;
            case InputEvent::Kind::Blur:
                event = event::FocusChanged {0, false};
                break;
            case InputEvent::Kind::Move:
                event = event::MouseMoved {
                    0, input.position.x, input.position.y, input.delta.x, input.delta.y, input.modifiers};
                break;
            case InputEvent::Kind::Down:
            case InputEvent::Kind::DoubleClick:
            case InputEvent::Kind::Up:
                event = event::MouseButtonChanged {0,
                                                   input.button,
                                                   input.kind != InputEvent::Kind::Up,
                                                   input.position.x,
                                                   input.position.y,
                                                   input.clicks,
                                                   input.modifiers};
                break;
            case InputEvent::Kind::Context:
                if (dispatch(
                        event::MouseButtonChanged {0, 1, true, input.position.x, input.position.y, 1, input.modifiers}))
                {
                    event =
                        event::MouseButtonChanged {0, 1, false, input.position.x, input.position.y, 1, input.modifiers};
                }
                break;
            case InputEvent::Kind::Wheel:
                if (dispatch(event::MouseMoved {0, input.position.x, input.position.y, 0, 0, input.modifiers}))
                {
                    event = event::MouseWheel {0, -input.wheel.x, -input.wheel.y, true, input.modifiers};
                }
                break;
            case InputEvent::Kind::Key:
                // IME process keys have no logical key. Text and composition arrive independently.
                if (input.key != Key::Unknown)
                {
                    event = event::KeyChanged {0, 0, input.key, 0, input.pressed, input.repeat, input.modifiers};
                }
                break;
            case InputEvent::Kind::Text:
                event = event::TextCommitted {0, input.text};
                break;
            case InputEvent::Kind::Composition:
                event = event::TextComposition {0, input.text, input.selection_begin, input.selection_length};
                break;
            case InputEvent::Kind::PointerEnter:
            case InputEvent::Kind::PointerLeave:
                event = event::MouseEnterChanged {0, input.kind == InputEvent::Kind::PointerEnter, input.modifiers};
                break;
            default:
                break;
            }
            if (event)
            {
                dispatch(*event);
            }
        }
        else if (op == "clipboard")
        {
            clipboard_ = message.at("text").get<str>();
            take(app_.write_clipboard({.text = clipboard_}));
        }
        else if (op == "scale")
        {
            auto changed = window_.native_window()->set_offscreen_scale(message.at("scale").get<float>());
            if (!changed)
            {
                notify("画布缩放未接纳：" + changed.error().message);
            }
        }
        else if (op == "semantic")
        {
            (void)window_.perform_external_semantic(message.at("node").get<NodeId>(), message.at("focus").get<bool>());
        }
        else if (op == "validate")
        {
            auto result = validate(message.at("files").get<std::map<str, str>>());
            StudioCanvas::publish(snapshot_, "validation-" + std::to_string(message.at("request").get<u64>()) + ".json",
                                  {
                                      {"accepted", bool(result)                            },
                                      {"message",  result ? str {} : result.error().message}
            });
            std::cout << "VALIDATED " << message.at("request").get<u64>() << std::endl;
        }
        else if (op == "mode")
        {
            mode(message.at("running").get<bool>());
        }
        else if (op == "pick")
        {
            picking_ = message.at("value").get<bool>();
            take(window_.set_design_mode(!running_ || picking_));
        }
        else if (op == "selection")
        {
            (void)window_.preview_selection(message.at("nodes").get<std::vector<NodeId>>(),
                                            message.at("handles").get<PreviewResizeHandles>());
        }
        else if (op == "outline")
        {
            (void)window_.preview_outline(message.at("bounds").get<std::optional<Rect>>(),
                                          message.at("stamp").get<PreviewStamp>());
        }
        else if (op == "state")
        {
            (void)window_.preview_visual_state(message.at("node").get<NodeId>(),
                                               message.at("state").get<std::optional<VisualState>>());
        }
        else if (op == "hidden")
        {
            if (auto control = window_.find(message.at("node").get<NodeId>()))
            {
                (void)control->set_visibility(message.at("value").get<bool>() ? Visibility::Hidden
                                                                              : Visibility::Visible);
            }
        }
    }
    if (batch)
    {
        command_ack_.processed = command_;
        command_ack_.batch     = batch;
        command_ack_.max_batch = std::max(command_ack_.max_batch, batch);
        ++command_ack_.batches;
        command_ack_.elapsed_us =
            std::chrono::duration_cast<std::chrono::microseconds>(SteadyClock::now() - started).count();
        std::cout << "ACK " << StudioCanvas::Json(command_ack_).dump() << std::endl;
    }
    if (auto clipboard = app_.read_clipboard(); clipboard && clipboard->text != clipboard_)
    {
        clipboard_ = std::move(clipboard->text);
        std::cout << "CLIPBOARD " << StudioCanvas::Json(clipboard_).dump() << std::endl;
    }
    const auto now = SteadyClock::now();
    if (now - sampled_ >= std::chrono::milliseconds(100))
    {
        sampled_ = now;
        sample();
    }
}
