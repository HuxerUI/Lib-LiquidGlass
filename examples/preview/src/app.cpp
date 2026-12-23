#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include <app_resources.h>
#include <huxerui/huxerui.h>
#include <huxerui/liquidglass.h>

namespace {

using namespace huxerui;
namespace glass = huxerui::liquidglass;

struct Scene {
  const char* tab;
  const char* title;
  const char* description;
  Color atmosphere;
  Color reflection;
  const ImageResource& icon;
};

constexpr std::array scenes{
    Scene{"Aurora", "Northern Light", "A soft aurora over a quiet horizon.",
          Color::Rgb(95, 96, 215), Color::Rgb(84, 226, 196), app::images::aurora},
    Scene{"Dusk", "Violet Horizon", "Coral light at the edge of evening.",
          Color::Rgb(134, 71, 190), Color::Rgb(244, 138, 129), app::images::dusk},
    Scene{"Tide", "Emerald Tide", "Blue light dissolving into green.",
          Color::Rgb(34, 100, 172), Color::Rgb(108, 213, 147), app::images::tide},
};

Bitmap MakeSky(const Scene& scene, bool light) {
  constexpr int width = 280;
  constexpr int height = 512;
  Bytes pixels;
  pixels.reserve(width * height * 4);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const float u = static_cast<float>(x) / width;
      const float v = static_cast<float>(y) / height;
      const auto fog = [u, v](Point center, Size radius) {
        const float dx = (u - center.x) / radius.width;
        const float dy = (v - center.y) / radius.height;
        return std::exp(-dx * dx - dy * dy);
      };
      const float broad = fog({0.76F, 0.48F}, {0.58F, 0.38F}) * 0.68F;
      const float reflection = fog({0.82F, 0.86F}, {0.38F, 0.18F}) * 0.66F;
      const float left = fog({0.18F, 0.90F}, {0.52F, 0.24F}) * 0.43F;
      const float crest = (0.145F + 0.024F * std::sin(u * 8.0F)) - v;
      const float header_reflection = std::exp(-std::pow(crest / 0.014F, 2.0F)) *
                                      fog({0.59F, 0.13F}, {0.17F, 0.09F}) * 0.21F;
      const float texture = static_cast<float>((x * 11 + y * 17 + (x * y) % 37) % 19 - 9) * 0.00074F;
      const auto channel = [&](float atmosphere, float highlight, float base) {
        const float value = base + (atmosphere - base) * (broad + left * (1.0F - broad));
        float blended = value + (highlight - value) * (reflection + header_reflection) + texture;
        if (light) blended = std::lerp(blended, 1.0F, 0.80F);
        return static_cast<std::byte>(std::lround(std::clamp(blended, 0.0F, 1.0F) * 255.0F));
      };
      pixels.insert(pixels.end(), {
          channel(scene.atmosphere.red, scene.reflection.red, 0.025F),
          channel(scene.atmosphere.green, scene.reflection.green, 0.041F),
          channel(scene.atmosphere.blue, scene.reflection.blue, 0.083F),
          std::byte{255},
      });
    }
  }
  return Bitmap::FromRgba8(width, height, std::move(pixels));
}

struct Atmosphere {
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode&, const Atmosphere& atmosphere)
        : scene_(atmosphere.scene), intensity_(atmosphere.intensity), light_(atmosphere.light) {}

    void Update(ViewNode&, const Atmosphere& atmosphere) {
      if (scene_ == atmosphere.scene && intensity_ == atmosphere.intensity && light_ == atmosphere.light) return;
      scene_ = atmosphere.scene;
      intensity_ = atmosphere.intensity;
      light_ = atmosphere.light;
      InvalidatePaint(PaintInvalidation::Content);
    }

    FrameResult OnFrame(ViewNode& node, const FrameInfo& frame) override {
      FrameResult result;
      if (!frame.reduced_motion) {
        phase_ = std::fmod(phase_ + static_cast<float>(frame.delta_time) * 0.38F, 6.283185F);
        result.wake_after = 1.0 / 30.0;
      }
      result.presentation_transform.translate_x = -node.Bounds().width * std::sin(phase_) * 0.019F;
      return result;
    }

    void PaintBehindContent(const ViewNode& node, PaintContext& paint) const override {
      const Rect bounds = node.Bounds();
      const auto& scene = scenes[scene_];
      static const auto skies = [] {
        std::array<std::array<Bitmap, scenes.size()>, 2> images;
        for (std::size_t i = 0; i < scenes.size(); ++i) {
          images[0][i] = MakeSky(scenes[i], false);
          images[1][i] = MakeSky(scenes[i], true);
        }
        return images;
      }();
      paint.DrawImage(skies[light_][scene_],
                      {-bounds.width * 0.048F, -bounds.height * 0.03F,
                       bounds.width * 1.10F, bounds.height * 1.06F});
      const float w = bounds.width;
      const float h = bounds.height;
      const float overscan = std::max(12.0F, w * 0.02F);
      const Color ribbon_color = light_ ? Color::Rgb(75, 102, 160) : Color::Rgb(197, 222, 252);
      for (int index = 0; index < 19 && intensity_ > 0.0F; ++index) {
        const float n = static_cast<float>(index);
        const float y = h * (0.66F + n * 0.023F);
        Path ribbon;
        ribbon.MoveTo({-overscan, y - h * 0.12F})
            .CubicTo({w * 0.30F, y + h * 0.10F}, {w * 0.51F, y - h * 0.10F}, {w + overscan, y - h * 0.16F});
        Color color = index % 3 == 0 ? scene.reflection : ribbon_color;
        color.alpha = ((index % 3 == 0 ? 0.44F : 0.27F) - n * 0.010F) * intensity_;
        paint.StrokePath(std::move(ribbon), color, StrokeStyle{.width = index % 3 == 0 ? 1.15F : 0.65F});
      }
      for (int index = 0; index < 32; ++index) {
        const float x = static_cast<float>((101 + index * 73) % 619) * w / 619.0F;
        const float y = static_cast<float>((17 + index * 41) % 359) * h / 359.0F;
        const float alpha = index % 7 == 0 ? 0.54F : 0.22F;
        paint.DrawCircle({x, y}, index % 7 == 0 ? 1.15F : 0.55F,
                         light_ ? Color::Rgb(95, 118, 167, alpha) : Color::Rgb(225, 245, 255, alpha));
      }
    }

  private:
    std::size_t scene_;
    float intensity_;
    bool light_;
    float phase_ = 0.0F;
  };

  std::size_t scene;
  float intensity;
  bool light;
  bool operator==(const Atmosphere&) const = default;
};

struct PreviewFilters {
  glass::GlassBackdropMode backdrop = glass::GlassBackdropMode::Refraction;
  bool light_background = false;
  bool show_ribbons = true;

  bool operator==(const PreviewFilters&) const = default;
};

[[huxerui::composable]]
View FilterPanel(glass::GlassPopoverContext popover, State<PreviewFilters> filters) {
  const PreviewFilters& initial = filters;
  const auto draft = UseState(initial);
  const PreviewFilters& current = draft;
  const auto& style = UseEnvironment<glass::GlassStyle>();
  static constexpr std::array modes{
      glass::GlassBackdropMode::Refraction, glass::GlassBackdropMode::Blur, glass::GlassBackdropMode::Solid,
  };
  const auto mode = std::ranges::find(modes, current.backdrop) - modes.begin();

  return Column {
    Text("Preview filters", TextRole::Title).With(Foreground(style.foreground)),
    glass::GlassSegmentedButton({"Refraction", "Blur", "Solid"}, static_cast<std::size_t>(mode),
        [draft](std::size_t next) {
          draft.Update([next](PreviewFilters& value) { value.backdrop = modes[next]; });
        }),
    glass::GlassCheckbox("Light background", current.light_background, [draft](bool next) {
      draft.Update([next](PreviewFilters& value) { value.light_background = next; });
    }),
    glass::GlassCheckbox("Show ribbons", current.show_ribbons, [draft](bool next) {
      draft.Update([next](PreviewFilters& value) { value.show_ribbons = next; });
    }),
    Row {
      glass::GlassButton("Cancel").OnClick([popover] { popover.Dismiss(); }),
      glass::GlassButton("Apply filters").OnClick([popover, filters, draft] {
        const PreviewFilters applied = draft;
        popover.Dismiss([filters, applied] { filters = applied; });
      }),
    }.With(Spacing(8.0F), MainAlign(MainAxisAlignment::End)),
  }.With(Frame{.width = 274.0F}, Padding(12.0F), Spacing(8.0F), CrossAlign(CrossAxisAlignment::Stretch));
}

[[huxerui::composable]]
View SceneDetailsPanel(BottomSheetContext sheet, const Scene& scene, const std::string& note, bool saved) {
  const auto& style = UseEnvironment<glass::GlassStyle>();
  auto secondary = style.foreground;
  secondary.alpha *= 0.8F;
  return Column {
    Text("Scene details", TextRole::Title).With(InheritForeground{}),
    Row {
      Image(scene.icon).Tint(style.focus).With(Frame{.width = 24.0F, .height = 24.0F}, Semantics{.hidden = true}),
      Text(scene.title).With(InheritForeground{}, Grow()),
      Text(saved ? "Saved" : "Unsaved").With(Foreground(secondary)),
    }.With(Spacing(10.0F), CrossAlign(CrossAxisAlignment::Center)),
    Column {
      Text("Scene note", TextRole::Label).With(InheritForeground{}),
      Text(note.empty() ? "No note for this scene." : note).With(Foreground(secondary)),
    }.With(Spacing(4.0F), CrossAlign(CrossAxisAlignment::Stretch)),
    Flow {
      Button("Done").OnClick([sheet] { sheet.Dismiss(); }).With(Foreground(style.focus)),
    }.With(MainAlign(MainAxisAlignment::End)),
  }.With(Spacing(12.0F), CrossAlign(CrossAxisAlignment::Stretch));
}

[[huxerui::composable]]
View SceneDetailsAction(std::size_t selected, State<std::array<TextEditingValue, scenes.size()>> notes, bool saved) {
  const auto sheets = UseBottomSheet();
  const auto& glass_style = UseEnvironment<glass::GlassStyle>();
  auto button = UseEnvironment<ButtonStyle>();
  button.normal = SurfaceStyle{
      .background = Color::Transparent(),
      .corner_radii = CornerRadii{12.0F},
  };
  button.label_style.foreground = glass_style.focus;
  button.label_style.decoration = TextDecoration::Underline;
  button.padding = EdgeInsets::Symmetric(4.0F, 0.0F);
  button.minimum_height = 44.0F;
  button.indication = Indication{
      .focus = IndicationLayer{.border = Border{.color = glass_style.focus, .width = 2.0F}},
      .hover = IndicationLayer{.fill = glass_style.hover, .placement = IndicationPlacement::BehindContent},
      .press = IndicationLayer{.fill = glass_style.selected_fill, .placement = IndicationPlacement::BehindContent},
  };
  ThemeDefinition theme;
  theme.Set(std::move(button));

  return Theme(std::move(theme), Button("Details").OnClick([sheets, selected, notes, saved] {
    sheets.Show(glass::GlassBottomSheet([selected, note = notes->at(selected).text, saved](BottomSheetContext sheet) {
      return SceneDetailsPanel(std::move(sheet), scenes[selected], note, saved);
    }));
  }).With(Semantics{.label = "Scene details"}));
}

[[huxerui::composable]]
View PreviewToolbar(
    State<std::size_t> selection,
    State<bool> reduce_motion,
    State<PreviewFilters> filters,
    std::function<void()> clear_note
) {
  const auto popup = UsePopup();
  const auto dialogs = UseDialog();
  const auto filter_anchor = glass::UseGlassPopoverAnchor();
  const auto menu_anchor = glass::UseGlassPopoverAnchor();

  return glass::GlassToolbar({
      glass::GlassIconButton(app::images::next_scene, "Next scene")
          .OnClick([selection] { selection = (selection + 1) % scenes.size(); })
          .With(Tooltip("Next scene")),
      glass::GlassIconButton(app::images::filters, "Filters").OnClick([popup, filter_anchor, filters] {
        glass::ShowGlassPopover(popup, filter_anchor, [filters](glass::GlassPopoverContext context) {
          return FilterPanel(std::move(context), filters);
        }, {.gap = 10.0F, .trap_focus = true});
      }).With(filter_anchor, Tooltip("Filters")),
      glass::GlassIconButton(app::images::more, "More actions").OnClick([
          popup, menu_anchor, dialogs, reduce_motion, filters, clear_note = std::move(clear_note)
      ] {
        glass::ShowGlassMenu(popup, menu_anchor, {
            {filters->light_background ? "Dark background" : "Light background", [filters] {
               filters.Update([](PreviewFilters& value) { value.light_background = !value.light_background; });
            }},
            {reduce_motion ? "Enable animations" : "Reduce motion", [reduce_motion] { reduce_motion = !reduce_motion; }},
            {"Clear scene note", [dialogs, clear_note] {
               dialogs.Show(glass::GlassDialog("Clear scene note?", "This clears the note for this scene.",
                                              "Clear note", "Cancel", clear_note,
                                              glass::GlassDialogConfirmRole::Destructive));
             }, static_cast<bool>(clear_note)},
        }, {.gap = 10.0F, .trap_focus = true});
      }).With(menu_anchor, Tooltip("More actions")),
  });
}

[[huxerui::composable]]
View Preview() {
  auto reduce_motion = UseState(false);
  auto intensity = UseState(0.82F);
  auto selection = UseState<std::size_t>(0);
  auto saved = UseState(std::array<bool, scenes.size()>{});
  auto notes = UseState(std::array<TextEditingValue, scenes.size()>{});
  auto note_validation = UseState(std::array<ValidationResult, scenes.size()>{});
  auto filters = UseState(PreviewFilters{});
  const std::size_t selected = selection;
  const auto& scene = scenes[selected];
  const bool is_saved = saved->at(selected);
  std::function<void()> clear_note;
  if (!notes->at(selected).text.empty()) {
    clear_note = [notes, note_validation, selected] {
      notes.Update([selected](auto& values) { values[selected] = {}; });
      note_validation.Update([selected](auto& values) { values[selected] = ValidationResult::None(); });
    };
  }
  const auto submit_note = [notes, note_validation, saved, selected] {
    const auto result = Required("Enter a scene note.")(notes->at(selected).text);
    note_validation.Update([&](auto& values) { values[selected] = result; });
    if (result.status == ValidationStatus::Valid) {
      saved.Update([selected](auto& values) { values[selected] = true; });
    }
  };
  const PreviewFilters filter = filters;
  const auto title_color = filter.light_background ? Color::Rgb(20, 31, 54) : Color::White();
  const auto body_color = filter.light_background ? Color::Rgb(47, 62, 92) : Color::Rgb(215, 229, 250);

  const auto& inherited_theme = UseTheme();
  auto theme = inherited_theme;
  theme.motion.reduced_motion = theme.motion.reduced_motion || reduce_motion;
  ThemeDefinition definition(std::move(theme));
  auto glass_style = filter.light_background ? glass::GlassStyle::Light() : glass::GlassStyle::Default();
  glass_style.backdrop = filter.backdrop;
  definition.Set(glass_style);
  definition.Set(glass::GlassBottomSheetStyle(glass_style, UseEnvironment<BottomSheetStyle>()));
  auto dialog_style = UseEnvironment<DialogStyle>();
  dialog_style.motion = glass::GlassDialogMotion();
  definition.Set(dialog_style);
  // The setting changes motion for the preview. The switch follows the inherited motion preference.
  ThemeDefinition switch_definition(inherited_theme);
  definition.Set(SystemBarsAppearance{
      .status_bar_background = Color::Transparent(),
      .navigation_bar_background = Color::Transparent(),
      .status_bar_content = filter.light_background ? SystemBarContentBrightness::Dark : SystemBarContentBrightness::Light,
      .navigation_bar_content = filter.light_background ? SystemBarContentBrightness::Dark : SystemBarContentBrightness::Light,
  });

  std::vector<StringVariant> options;
  std::vector<glass::GlassTabItem> tabs;
  options.reserve(scenes.size());
  tabs.reserve(scenes.size());
  for (const auto& tab_scene : scenes) {
    options.emplace_back(tab_scene.tab);
    tabs.push_back({
        tab_scene.tab,
        Image(tab_scene.icon).With(Frame{.width = 18.0F, .height = 18.0F}),
    });
  }

  return Theme(std::move(definition), Stack {
    Canvas([](PaintContext&, Size) {}).With(
        Atmosphere{selected, filter.show_ribbons ? intensity : 0.0F, filter.light_background}
    ),
    Column {
      Row {
        Text("Liquid Glass", TextRole::Title).LineLimit(1).With(FontSize(20.0F), Foreground(title_color), Grow()),
        PreviewToolbar(selection, reduce_motion, filters, std::move(clear_note)),
      }.With(Spacing(12.0F), CrossAlign(CrossAxisAlignment::Center)),
      ScrollView(Column {
        Text(scene.title, TextRole::Title).With(Foreground(title_color), FontSize(42.0F)),
        Row {
          Text(scene.description).With(Foreground(body_color)),
          SceneDetailsAction(selected, notes, is_saved).With(LayoutPriority{1.0F}),
        }.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Center)),
        Row {
          glass::GlassTextField(
              "Scene note", notes->at(selected), [notes, note_validation, selected](const TextEditingValue& next) {
                const bool text_changed = next.text != notes->at(selected).text;
                notes.Update([&](auto& values) { values[selected] = next; });
                if (text_changed && note_validation->at(selected).IsInvalid()) {
                  note_validation.Update([selected](auto& values) { values[selected] = ValidationResult::None(); });
                }
              },
              {.validation = note_validation->at(selected), .on_submitted = submit_note}
          ).Key(scene.tab).With(Grow()),
          glass::GlassButton(is_saved ? "Unsave scene" : "Save scene")
              .OnClick([saved, selected, is_saved, submit_note] {
                if (is_saved) saved.Update([selected](auto& values) { values[selected] = false; });
                else submit_note();
              })
              .With(Frame{.min_width = 116.0F}),
        }.With(Spacing(10.0F), CrossAlign(CrossAxisAlignment::Start)),
        Row {
          Column {
            Text("Ribbon intensity", TextRole::Label).With(
                Foreground(body_color),
                Semantics{.hidden = true}
            ),
            glass::GlassSlider("Ribbon intensity", intensity, [intensity](float next) { intensity = next; })
                .With(Enabled(filter.show_ribbons)),
          }.With(Grow(), CrossAlign(CrossAxisAlignment::Stretch)),
          glass::GlassSelect("Scene", std::move(options), selected, [selection](std::size_t next) { selection = next; })
              .With(Frame{.width = 108.0F}),
        }.With(Spacing(10.0F), CrossAlign(CrossAxisAlignment::Center)),
        Row {
          Theme(
              std::move(switch_definition),
              glass::GlassSwitch("Reduce motion", reduce_motion, [reduce_motion](bool next) {
                reduce_motion = next;
              }).With(Foreground(body_color))
          ),
        },
      }.With(Spacing(10.0F), MainAlign(MainAxisAlignment::Center), CrossAlign(CrossAxisAlignment::Stretch)))
          .FillViewport().With(Grow()),
      glass::GlassTabBar(std::move(tabs), selected, [selection](std::size_t next) { selection = next; }),
    }.With(Padding(22.0F), SafeAreaPadding{}, CrossAlign(CrossAxisAlignment::Stretch)),
  }.With(Background(Color::Rgb(8, 13, 28)), Align(HorizontalAlignment::Stretch, VerticalAlignment::Stretch)));
}

View App() {
  return Preview();
}

} // namespace

const Application application{
    App,
    {
        .window = {
            .title = "LiquidGlass Preview",
            .initial_size = {760.0F, 660.0F},
            .minimum_size = Size{320.0F, 490.0F},
            .content_mode = WindowContentMode::EdgeToEdge,
        },
        .show_debug_overlay = false,
    }
};
