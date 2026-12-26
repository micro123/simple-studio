#include "toolbox.hpp"
#include <libsimple/native_gui/display.hpp>
#include <map>

namespace StudioProject
{
    using namespace StudioUi;

    const char *control_icon(const str &type)
    {
        static const std::map<str, const char *> glyphs {
            {"Border",             "\ue640"},
            {"GroupBox",           "\ue640"},
            {"Canvas",             "\ue641"},
            {"CanvasView",         "\ue641"},
            {"Grid",               "\ue642"},
            {"UniformGrid",        "\ue642"},
            {"Panel",              "\ue643"},
            {"Container",          "\ue643"},
            {"Row",                "\ue644"},
            {"Button",             "\ue645"},
            {"FlyoutButton",       "\ue646"},
            {"MenuButton",         "\ue646"},
            {"ComboBox",           "\ue646"},
            {"ChoicePicker",       "\ue646"},
            {"HyperlinkButton",    "\ue647"},
            {"RadioButton",        "\ue648"},
            {"Knob",               "\ue648"},
            {"RepeatButton",       "\ue649"},
            {"RefreshContainer",   "\ue649"},
            {"SplitButton",        "\ue64a"},
            {"ToggleSplitButton",  "\ue64a"},
            {"ToggleButton",       "\ue64b"},
            {"ToggleSwitch",       "\ue64b"},
            {"SegmentedButton",    "\ue64c"},
            {"SelectorBar",        "\ue64c"},
            {"CheckBox",           "\ue64d"},
            {"MultiSelect",        "\ue64d"},
            {"TextBlock",          "\ue64e"},
            {"Label",              "\ue64e"},
            {"MarqueeText",        "\ue64e"},
            {"TextBox",            "\ue64f"},
            {"AutoCompleteBox",    "\ue64f"},
            {"MaskedTextBox",      "\ue64f"},
            {"TextArea",           "\ue650"},
            {"RichTextBlock",      "\ue650"},
            {"RichTextBox",        "\ue650"},
            {"DocumentView",       "\ue650"},
            {"NumberBox",          "\ue651"},
            {"NumericUpDown",      "\ue651"},
            {"NumericReadout",     "\ue651"},
            {"MeasurementValue",   "\ue651"},
            {"PasswordBox",        "\ue652"},
            {"Slider",             "\ue653"},
            {"ScrollBar",          "\ue653"},
            {"AnnotatedScrollBar", "\ue653"},
            {"RangeSlider",        "\ue654"},
            {"GridSplitter",       "\ue654"},
            {"ImageView",          "\ue655"},
            {"ImageViewport",      "\ue655"},
            {"Icon",               "\ue656"},
            {"RatingControl",      "\ue656"},
            {"Calendar",           "\ue657"},
            {"DatePicker",         "\ue657"},
            {"DateTimePicker",     "\ue657"},
            {"TimePicker",         "\ue658"},
            {"ColorPicker",        "\ue659"},
            {"ThemeScope",         "\ue659"},
            {"ListBox",            "\ue65a"},
            {"ListView",           "\ue65a"},
            {"ItemsRepeater",      "\ue65a"},
            {"ItemsView",          "\ue65a"},
            {"MenuBar",            "\ue65a"},
            {"MenuItem",           "\ue65a"},
            {"ContextMenu",        "\ue65a"},
            {"CommandBar",         "\ue65a"},
            {"CommandPalette",     "\ue65a"},
            {"CommandBarFlyout",   "\ue65a"},
            {"GridColumn",         "\ue65b"},
            {"DataGrid",           "\ue65b"},
            {"TreeDataGrid",       "\ue65b"},
            {"PropertyGrid",       "\ue65b"},
            {"TreeView",           "\ue65c"},
            {"NavigationView",     "\ue65c"},
            {"CartesianChart",     "\ue65d"},
            {"TrendPlot",          "\ue65d"},
            {"TrendView",          "\ue65d"},
            {"TimelineView",       "\ue65d"},
            {"SpectrogramView",    "\ue65d"},
            {"WaterfallView",      "\ue65d"},
            {"HeatmapView",        "\ue65d"},
            {"PieChart",           "\ue65e"},
            {"PhasorChart",        "\ue65e"},
            {"WaveformView",       "\ue65f"},
            {"WaveformSeekBar",    "\ue65f"},
            {"RadialGauge",        "\ue660"},
            {"LimitGauge",         "\ue660"},
            {"ProgressBar",        "\ue661"},
            {"LinearGauge",        "\ue661"},
            {"StatusBar",          "\ue661"},
            {"ProgressTextBlock",  "\ue661"},
            {"ProgressRing",       "\ue662"},
            {"StatusLight",        "\ue662"},
            {"ToolTip",            "\ue663"},
            {"Popup",              "\ue663"},
            {"TeachingTip",        "\ue663"},
            {"MessageBar",         "\ue663"},
            {"ToastHost",          "\ue663"},
            {"InfoBadge",          "\ue663"},
            {"ContentDialog",      "\ue663"},
            {"FormFlyout",         "\ue663"},
            {"TabControl",         "\ue664"},
            {"TabItem",            "\ue664"},
            {"TabView",            "\ue664"},
            {"Ribbon",             "\ue664"},
            {"RibbonTab",          "\ue664"},
            {"RibbonGroup",        "\ue664"},
            {"DockPanel",          "\ue665"},
            {"DockLayout",         "\ue665"},
            {"DockItem",           "\ue665"},
            {"SplitView",          "\ue665"},
            {"Expander",           "\ue666"},
            {"SettingsExpander",   "\ue666"},
            {"ScrollView",         "\ue667"},
            {"Viewbox",            "\ue667"},
            {"FlipView",           "\ue667"},
            {"SwipeControl",       "\ue667"},
            {"NodeGraphView",      "\ue668"},
            {"TopologyView",       "\ue668"},
            {"PersonPicture",      "\ue669"},
            {"FileBrowser",        "\ue66a"},
            {"FilePicker",         "\ue66a"},
            {"侧栏布局",           "\ue665"},
            {"数据工具栏",         "\ue66c"},
            {"数据表格",           "\ue65b"},
            {"页尾状态",           "\ue66d"},
            {"分页视图",           "\ue664"},
            {"文件菜单",           "\ue646"},
            {"双栏表单",           "\ue66b"},
            {"操作按钮组",         "\ue66c"},
            {"标题卡片",           "\ue66d"},
            {"SettingsCard",       "\ue66d"},
            {"TitleBar",           "\ue66d"},
            {"TitleBarContent",    "\ue66d"},
            {"WrapPanel",          "\ue66e"},
            {"Steps",              "\ue66f"},
            {"StepItem",           "\ue66f"},
            {"Wizard",             "\ue66f"},
            {"Pager",              "\ue66f"},
            {"PipsPager",          "\ue66f"},
            {"BreadcrumbBar",      "\ue66f"},
            {"EmbeddedKeyboard",   "\ue670"},
            {"TagInput",           "\ue671"},
            {"Separator",          "\ue672"},
            {"ContentControl",     "\ue673"},
            {"ContentPresenter",   "\ue673"},
            {"NavigationFrame",    "\ue673"},
            {"ItemTemplate",       "\ue673"},
            {"DropTarget",         "\ue673"},
        };
        auto it = glyphs.find(type);
        return it == glyphs.end() ? "\ue612" : it->second;
    }

    static void add_icon(Container &row, const str &type, Color ink)
    {
        auto *icon = add<Icon>(row, {.width = 18, .height = 18, .vertical_alignment = Alignment::Center});
        take(icon->set_glyph(control_icon(type)));
        take(icon->set_style({.foreground = ink, .font_size = 17, .font_family = "Studio Icons"}));
    }

    std::unique_ptr<Container> structure_item(const StructureRow &item, const FluentPalette &colors)
    {
        auto row = std::make_unique<Container>(Flow::Row);
        take(row->set_hit_test_visible(false));
        take(row->set_layout({
            .padding = {float(std::min<size_t>(item.depth, 8) * 12 + 2), 0, 4, 0},
            .gap     = 4
        }));
        auto *arrow = label(*row, item.branch ? (item.folded ? "▸" : "▾") : "", colors.secondary_text, 12, 400,
                            {.width = 12, .vertical_alignment = Alignment::Center});
        arrow->set_center_ink(true);
        add_icon(*row, item.type, item.instance ? colors.accent : colors.info_text);
        if (!item.name.empty())
        {
            auto *name = label(*row, item.name, colors.text, 13, 400,
                               {.max_width = 92, .vertical_alignment = Alignment::Center});
            name->set_center_ink(true);
            name->set_scroll_on_overflow(true);
        }
        auto *type = label(*row, (item.name.empty() ? str {} : "· ") + item.type,
                           item.name.empty() ? colors.text : colors.secondary_text, 13, 400,
                           {.flex = 1, .vertical_alignment = Alignment::Center});
        type->set_center_ink(true);
        type->set_scroll_on_overflow(true);
        if (item.dynamic || item.instance || item.read_only || item.locked || item.masked)
        {
            label(*row,
                  item.masked      ? (item.locked ? "锁定·隐藏" : "隐藏")
                  : item.locked    ? "锁定"
                  : item.dynamic   ? "动态只读"
                  : item.read_only ? "只读"
                                   : "实例",
                  colors.info_text, 11, 400, {.vertical_alignment = Alignment::Center})
                ->set_center_ink(true);
        }
        return row;
    }

    std::unique_ptr<Container> toolbox_item(const str &type, Color ink)
    {
        auto row = std::make_unique<Container>(Flow::Row);
        take(row->set_hit_test_visible(false));
        take(row->set_layout({.gap = 7}));
        add_icon(*row, type, ink);
        auto *name = add<TextBlock>(*row, {.flex = 1, .vertical_alignment = Alignment::Center}, type);
        name->set_wrap(false);
        name->set_center_ink(true);
        name->set_scroll_on_overflow(true);
        take(name->set_style({.font_size = 12}));
        return row;
    }
} // namespace StudioProject
