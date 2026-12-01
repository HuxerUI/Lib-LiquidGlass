#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include <huxerui/huxerui.h>
#include <huxerui/liquidglass.h>

namespace {

using namespace huxerui;

struct Scene {
  const char* tab;
  const char* title;
  const char* description;
  Color atmosphere;
  Color reflection;
};

constexpr std::array scenes{
    Scene{"Aurora", "Northern Light", "A soft aurora over a quiet horizon.",
          Color::Rgb(95, 96, 215), Color::Rgb(84, 226, 196)},
    Scene{"Dusk", "Violet Horizon", "Coral light at the edge of evening.",
          Color::Rgb(134, 71, 190), Color::Rgb(244, 138, 129)},
    Scene{"Tide", "Emerald Tide", "Blue light dissolving into green.",
          Color::Rgb(34, 100, 172), Color::Rgb(108, 213, 147)},
};

Bitmap MakeSky(const Scene& scene) {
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
        const float blended = value + (highlight - value) * (reflection + header_reflection) + texture;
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
    Extension(ViewNode&, const Atmosphere& atmosphere) : scene_(atmosphere.scene), intensity_(atmosphere.intensity) {}

    void Update(ViewNode&, const Atmosphere& atmosphere) {
      if (scene_ == atmosphere.scene && intensity_ == atmosphere.intensity) return;
      scene_ = atmosphere.scene;
      intensity_ = atmosphere.intensity;
      InvalidatePaint(PaintInvalidation::Content);
    }

    FrameResult OnFrame(ViewNode&, const FrameInfo& frame) override {
      if (frame.reduced_motion) return {};
      if (frame.delta_time > 0.0) {
        phase_ = std::fmod(phase_ + static_cast<float>(frame.delta_time) * 0.38F, 6.283185F);
        InvalidatePaint(PaintInvalidation::Content);
      }
      return {.wake_after = 1.0 / 30.0};
    }

    void PaintBehindContent(const ViewNode& node, PaintContext& paint) const override {
      const Rect bounds = node.Bounds();
      const auto& scene = scenes[scene_];
      paint.PushClip(bounds);
      static const auto skies = [] {
        std::array<Bitmap, scenes.size()> images;
        for (std::size_t i = 0; i < scenes.size(); ++i) images[i] = MakeSky(scenes[i]);
        return images;
      }();
      const float drift = std::sin(phase_);
      paint.DrawImage(skies[scene_],
                      {-bounds.width * (0.048F + drift * 0.019F), -bounds.height * 0.03F,
                       bounds.width * 1.10F, bounds.height * 1.06F});
      const float w = bounds.width;
      const float h = bounds.height;
      for (int index = 0; index < 19; ++index) {
        const float n = static_cast<float>(index);
        const float y = h * (0.66F + n * 0.023F);
        const float bend = 0.10F + drift * 0.018F;
        Path ribbon;
        ribbon.MoveTo({-12.0F, y - h * 0.12F})
            .CubicTo({w * 0.30F, y + h * 0.10F}, {w * 0.51F, y - h * bend}, {w + 12.0F, y - h * 0.16F});
        Color color = index % 3 == 0 ? scene.reflection : Color::Rgb(197, 222, 252);
        color.alpha = ((index % 3 == 0 ? 0.44F : 0.27F) - n * 0.010F) * intensity_;
        paint.StrokePath(std::move(ribbon), color, StrokeStyle{.width = index % 3 == 0 ? 1.15F : 0.65F});
      }
      for (int index = 0; index < 32; ++index) {
        const float x = static_cast<float>((101 + index * 73) % 619) * w / 619.0F;
        const float y = static_cast<float>((17 + index * 41) % 359) * h / 359.0F;
        paint.DrawCircle({x, y}, index % 7 == 0 ? 1.15F : 0.55F,
                         Color::Rgb(225, 245, 255, index % 7 == 0 ? 0.54F : 0.22F));
      }
      paint.PopClip();
    }

  private:
    std::size_t scene_;
    float intensity_;
    float phase_ = 0.0F;
  };

  std::size_t scene;
  float intensity;
  bool operator==(const Atmosphere&) const = default;
};

View TabIcon(std::size_t index) {
  static const auto icons = [] {
    const std::array<Path, scenes.size()> paths{
        Path().MoveTo({2, 14}).CubicTo({6, 3}, {11, 7}, {16, 3})
            .MoveTo({3, 16}).CubicTo({7, 8}, {12, 12}, {16, 8}),
        Path().MoveTo({3, 12}).LineTo({15, 12}).MoveTo({5, 15}).LineTo({13, 15})
            .MoveTo({5, 12}).CubicTo({5, 6}, {13, 6}, {13, 12}).MoveTo({9, 3}).LineTo({9, 5}),
        Path().MoveTo({2, 8}).CubicTo({5, 3}, {7, 3}, {9, 8}).CubicTo({11, 13}, {14, 13}, {16, 8})
            .MoveTo({2, 13}).CubicTo({5, 8}, {7, 8}, {9, 13}).CubicTo({11, 18}, {14, 18}, {16, 13}),
    };
    std::array<VectorAsset, scenes.size()> assets;
    for (std::size_t i = 0; i < paths.size(); ++i) {
      assets[i] = VectorAsset::Create(Size{18.0F, 18.0F}, [&](VectorBuilder& builder) {
        builder.StrokePath(paths[i], Color::White(), StrokeStyle{.width = 1.45F});
      });
    }
    return assets;
  }();
  return Image(icons[index]).With(Frame{.width = 18.0F, .height = 18.0F});
}

[[huxerui::composable]]
View ActionsButton(
    State<std::array<bool, scenes.size()>> saved, State<std::size_t> selection, State<bool> reduce_motion
) {
  auto popup = UsePopup();
  auto menu_anchor = liquidglass::UseGlassMenuAnchor();
  return liquidglass::GlassButton("Actions").OnClick([popup, menu_anchor, saved, selection, reduce_motion] {
    const std::size_t selected = selection;
    liquidglass::ShowGlassMenu(popup, menu_anchor, {
        {saved->at(selected) ? "Unsave scene" : "Save scene", [saved, selected] {
           saved.Update([selected](auto& values) { values[selected] = !values[selected]; });
        }},
        {"Next scene", [selection] { selection = (selection + 1) % scenes.size(); }},
        {reduce_motion ? "Enable animations" : "Reduce motion", [reduce_motion] { reduce_motion = !reduce_motion; }},
    }, {.gap = 10.0F, .trap_focus = true});
  }).With(menu_anchor);
}

[[huxerui::composable]]
View Preview() {
  auto reduce_motion = UseState(false);
  auto intensity = UseState(0.82F);
  auto selection = UseState<std::size_t>(0);
  auto saved = UseState(std::array<bool, scenes.size()>{});
  const std::size_t selected = selection;
  const auto& scene = scenes[selected];
  const bool is_saved = saved->at(selected);

  const auto& inherited_theme = UseTheme();
  auto theme = inherited_theme;
  theme.motion.reduced_motion = theme.motion.reduced_motion || reduce_motion;
  ThemeDefinition definition(std::move(theme));
  // The setting changes motion for the preview. The switch follows the inherited motion preference.
  ThemeDefinition switch_definition(inherited_theme);
  definition.Set(SystemBarsAppearance{
      .status_bar_background = Color::Transparent(),
      .navigation_bar_background = Color::Transparent(),
      .status_bar_content = SystemBarContentBrightness::Light,
      .navigation_bar_content = SystemBarContentBrightness::Light,
  });

  std::vector<liquidglass::GlassTabItem> tabs;
  tabs.reserve(scenes.size());
  for (std::size_t i = 0; i < scenes.size(); ++i) {
    tabs.push_back({
        scenes[i].tab,
        TabIcon(i),
    });
  }

  return Theme(std::move(definition), Stack {
    Canvas([](PaintContext&, Size) {}).With(Atmosphere{selected, intensity}),
    Column {
      Row {
        Text("Liquid Glass", TextRole::Title).With(FontSize(20.0F), Foreground(Color::White()), Grow()),
        Theme(
            std::move(switch_definition),
            liquidglass::GlassSwitch("Reduce motion", reduce_motion, [reduce_motion](bool next) {
              reduce_motion = next;
            })
        ),
      }.With(Spacing(10.0F), CrossAlign(CrossAxisAlignment::Center)),
      Spacer().With(Grow()),
      Column {
        Text(scene.title, TextRole::Title).With(Foreground(Color::White()), FontSize(42.0F)),
        Text(scene.description).With(Foreground(Color::Rgb(215, 229, 250))),
        Row {
          liquidglass::GlassButton(is_saved ? "Saved" : "Save scene")
              .OnClick([saved, selected] {
                saved.Update([selected](auto& values) { values[selected] = !values[selected]; });
              })
              .With(Frame{.height = 48.0F, .min_width = 116.0F}),
          ActionsButton(saved, selection, reduce_motion),
        }.With(Spacing(12.0F)),
        Column {
          Text("Ribbon intensity", TextRole::Label).With(
              Foreground(Color::Rgb(215, 229, 250)),
              Semantics{.hidden = true}
          ),
          liquidglass::GlassSlider("Ribbon intensity", intensity, [intensity](float next) { intensity = next; }),
        }.With(CrossAlign(CrossAxisAlignment::Stretch)),
      }.With(Spacing(13.0F), CrossAlign(CrossAxisAlignment::Stretch)),
      Spacer().With(Grow()),
      liquidglass::GlassTabBar(std::move(tabs), selected, [selection](std::size_t next) { selection = next; }),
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
