#include <huxerui/liquidglass.h>

#include <algorithm>
#include <stdexcept>
#include <utility>

#include <huxerui/environment.h>
#include <huxerui/layout.h>
#include <huxerui/theme.h>

namespace huxerui::liquidglass {
namespace {

struct SheetHandleExtent {
  using Value = float;
};

class SheetViewport final : public Layout<SheetViewport> {
public:
  using Layout::Layout;

  static LayoutResult Measure(LayoutContext& context, ViewNode& node, Constraints constraints) {
    constexpr float top_gap = 16.0F;
    // The SDK measures the handle and body with the same height limit. Reserve the handle above the scroll viewport.
    const float reserved = top_gap + node.LayoutValueOr<SheetHandleExtent>(0.0F);
    constraints.max_height = std::max(constraints.min_height, constraints.max_height - reserved);
    auto& child = node.ChildAt(0);
    const auto size = context.Measure(child, constraints);
    LayoutResult result;
    result.SetSize(size).Place(child, {});
    return result;
  }
};

[[huxerui::composable]]
View GlassBottomSheetContent(BottomSheetContext sheet, const BottomSheetFactory& content) {
  const auto& glass = UseEnvironment<GlassStyle>();
  const auto& style = UseEnvironment<BottomSheetStyle>();
  const bool has_handle = style.drag_handle.alpha > 0.0F && style.drag_handle_size.width > 0.0F &&
      style.drag_handle_size.height > 0.0F;
  const float handle_extent = has_handle
      ? style.drag_handle_size.height + style.drag_handle_padding.top + style.drag_handle_padding.bottom
      : 0.0F;

  auto tokens = UseTheme();
  tokens.interactions.focus_ring.color = glass.focus;
  ThemeDefinition theme(std::move(tokens));
  auto button = UseEnvironment<ButtonStyle>();
  auto pressed = glass.foreground;
  pressed.alpha *= 0.17F;
  button.normal = SurfaceStyle{
      .background = glass.hover,
      .corner_radii = CornerRadii{24.0F},
  };
  button.label_style.foreground = glass.foreground;
  button.minimum_height = 48.0F;
  button.indication = Indication{
      .hover = IndicationLayer{.fill = glass.hover, .placement = IndicationPlacement::BehindContent},
      .press = IndicationLayer{.fill = pressed, .placement = IndicationPlacement::BehindContent},
  };
  theme.Set(std::move(button));

  auto rim = glass.border;
  if (glass.backdrop != GlassBackdropMode::Solid) rim.alpha *= 0.60F;

  return SheetViewport {
    Stack {
      ScrollView(Theme(std::move(theme), Scope([sheet, content] {
        return content(sheet);
      }).With(Padding(20.0F))))
    }.With(
        CornerRadius(28.0F), ClipChildren{}, Foreground(glass.foreground),
        GlassSurface{
            .optics = {.blur_sigma = 5.5F, .refraction = 8.0F, .edge_width = 12.0F, .dispersion = 0.15F,
                       .highlight = 0.24F},
            .use_theme_tint = true,
        },
        Border{.color = rim}
    )
  }.LayoutValue<SheetHandleExtent>(handle_extent).With(Padding{EdgeInsets{0.0F, 12.0F, 12.0F, 12.0F}});
}

} // namespace

BottomSheetStyle GlassBottomSheetStyle(const GlassStyle& glass, BottomSheetStyle style) {
  style.surface = SurfaceStyle{
      .background = Color::Transparent(),
      .corner_radii = CornerRadii{},
      .shadow = Shadow{Color::Transparent(), {}, 0.0F, 0.0F},
  };
  style.drag_handle = glass.foreground;
  style.drag_handle.alpha *= 0.46F;
  style.drag_handle_size = Size{32.0F, 4.0F};
  style.drag_handle_padding = EdgeInsets{.top = 22.0F, .bottom = 4.0F};
  style.maximum_width = std::min(style.maximum_width, 480.0F);
  return style;
}

BottomSheetFactory GlassBottomSheet(BottomSheetFactory content) {
  if (!content) throw std::invalid_argument("HuxerUI LiquidGlass bottom sheet requires a content factory");
  return [content = std::move(content)](BottomSheetContext sheet) {
    return GlassBottomSheetContent(std::move(sheet), content);
  };
}

} // namespace huxerui::liquidglass
