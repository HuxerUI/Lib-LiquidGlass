#include <huxerui/liquidglass.h>

#include <stdexcept>
#include <utility>

#include <huxerui/environment.h>
#include <huxerui/layout.h>
#include <huxerui/theme.h>

namespace huxerui::liquidglass {
namespace {

[[huxerui::composable]]
View GlassDialogContent(DialogContext dialog, const StringVariant& title, const StringVariant& message,
                        const StringVariant& confirm_label, const StringVariant& cancel_label,
                        const std::function<void()>& on_confirm, GlassDialogConfirmRole confirm_role) {
  const auto& glass = UseEnvironment<GlassStyle>();
  const auto& dialog_style = UseEnvironment<DialogStyle>();
  auto title_style = dialog_style.title_style;
  title_style.font = title_style.font.WithWeight(FontWeight::SemiBold);
  title_style.foreground = glass.foreground;
  auto message_style = dialog_style.message_style;
  message_style.foreground = glass.foreground;
  message_style.foreground.alpha *= 0.82F;

  auto tokens = UseTheme();
  tokens.interactions.focus_ring.color = glass.focus;
  ThemeDefinition action_theme(std::move(tokens));
  auto label_style = dialog_style.negative_action_style;
  label_style.foreground = glass.foreground;
  Color action_fill = glass.foreground;
  action_fill.alpha *= 0.08F;
  Color press_fill = glass.hover;
  press_fill.alpha = glass.hover.alpha + (1.0F - glass.hover.alpha) * 0.12F;
  action_theme.Set(ButtonStyle{
      .normal = SurfaceStyle{
          .background = action_fill,
          .corner_radii = CornerRadii{24.0F},
      },
      .label_style = std::move(label_style),
      .padding = EdgeInsets::Symmetric(16.0F, 8.0F),
      .minimum_width = 96.0F,
      .minimum_height = 48.0F,
      .indication = Indication{
          .hover = IndicationLayer{.fill = glass.hover, .placement = IndicationPlacement::BehindContent},
          .press = IndicationLayer{.fill = press_fill, .placement = IndicationPlacement::BehindContent},
      },
  });
  const bool destructive = confirm_role == GlassDialogConfirmRole::Destructive;
  const Color confirm_foreground = destructive ? glass.error : glass.focus;
  Color confirm_fill = action_fill;
  if (!destructive) {
    confirm_fill = glass.focus;
    confirm_fill.alpha *= 0.15F;
  }

  return Column {
    Text(title, TextRole::Title).Style(std::move(title_style)),
    Text(message).Style(std::move(message_style)),
    Theme(std::move(action_theme), Flow {
      Button(cancel_label).OnClick([dialog] { dialog.Dismiss(); }),
      Button(confirm_label).OnClick([dialog, on_confirm] {
        if (dialog.Dismiss()) on_confirm();
      }).With(Background(confirm_fill), Foreground(confirm_foreground)),
    }.With(Spacing(8.0F), MainAlign(MainAxisAlignment::End))),
  }.With(
      Frame{.width = 312.0F}, Padding(20.0F), Spacing(10.0F), CrossAlign(CrossAxisAlignment::Stretch),
      CornerRadius(26.0F),
      GlassSurface{
          .optics = {.blur_sigma = 6.0F, .refraction = 10.0F, .edge_width = 13.0F, .dispersion = 0.2F, .highlight = 0.26F},
          .use_theme_tint = true,
      },
      Shadow{Color::Rgb(4, 8, 22, 0.22F), {0.0F, 6.0F}, 18.0F, 0.0F}
  );
}

} // namespace

PresentationMotion GlassDialogMotion() {
  return {
      .enter = PresentationEffect{TweenSpec{.duration = 0.20, .easing = Easing::EaseOut}}
          .Opacity(0.0F)
          .Scale(0.94F),
      .exit = PresentationEffect{TweenSpec{.duration = 0.13, .easing = Easing::EaseIn}}
          .Opacity(0.0F)
          .Scale(0.94F),
  };
}

DialogFactory GlassDialog(StringVariant title, StringVariant message, StringVariant confirm_label,
                         StringVariant cancel_label, std::function<void()> on_confirm, GlassDialogConfirmRole confirm_role) {
  if (!on_confirm) throw std::invalid_argument("HuxerUI LiquidGlass dialog requires a confirmation handler");
  return [title = std::move(title), message = std::move(message), confirm_label = std::move(confirm_label),
          cancel_label = std::move(cancel_label), on_confirm = std::move(on_confirm), confirm_role](DialogContext dialog) {
    return GlassDialogContent(std::move(dialog), title, message, confirm_label, cancel_label, on_confirm, confirm_role);
  };
}

} // namespace huxerui::liquidglass
