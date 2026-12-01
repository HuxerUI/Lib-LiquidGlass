#include <huxerui/liquidglass.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

#include <huxerui/environment.h>
#include <huxerui/indication.h>
#include <huxerui/layout.h>
#include <huxerui/semantics.h>
#include <huxerui/state.h>
#include <huxerui/task.h>

namespace huxerui::liquidglass {

struct GlassPopoverAccess {
  static GlassPopoverContext Create(LayerId id, std::function<void(std::function<void()>)> dismiss) {
    return GlassPopoverContext(id, std::move(dismiss));
  }
};

namespace {

constexpr Options popover_optics{.blur_sigma = 5.5F, .refraction = 11.0F, .edge_width = 12.0F,
                                 .dispersion = 0.35F, .highlight = 0.51F};

struct PopoverDismissal {
  bool requested = false;
  std::function<void()> action;
};

using DismissalState = std::shared_ptr<State<PopoverDismissal>>;

void RequestPopoverDismissal(const State<PopoverDismissal>& dismissal, std::function<void()> action = {}) {
  if (!dismissal->requested) dismissal = PopoverDismissal{true, std::move(action)};
}

struct PopoverVisual {
  Rect panel;
  Point source;
  Point join;
  Point outward;
  float neck = 0.0F;
  float content_scale = 0.01F;

  bool operator==(const PopoverVisual&) const = default;
};

float SmoothProgress(float start, float end, float value) {
  const float t = std::clamp((value - start) / (end - start), 0.0F, 1.0F);
  return t * t * (3.0F - 2.0F * t);
}

BackdropFilter PopoverGlass(const PopoverVisual& visual, Rect capture, Color tint) {
  static const auto shader = [] {
    constexpr auto body = R"(
float panel_edge(MENU_VEC2 p, MENU_VEC2 center, MENU_VEC2 half_size) {
  float radius = min(20.0, min(half_size.x, half_size.y));
  MENU_VEC2 corner = abs(p - center) - half_size + MENU_VEC2(radius, radius);
  return length(max(corner, MENU_VEC2(0.0, 0.0))) + min(max(corner.x, corner.y), 0.0) - radius;
}

float popover_edge(MENU_VEC2 p, MENU_VEC2 center, MENU_VEC2 half_size,
                   MENU_VEC2 source, MENU_VEC2 join, MENU_VEC2 outward, float neck) {
  float panel = panel_edge(p, center, half_size);
  if (neck <= 0.01) return panel;
  MENU_VEC2 tangent = MENU_VEC2(-outward.y, outward.x);
  float along = dot(p - source, outward);
  float reach = max(dot(join - source, outward), 0.01);
  float t = clamp(along / reach, 0.0, 1.0);
  float curve = t * t * (3.0 - 2.0 * t);
  float across = dot(p - source, tangent) - dot(join - source, tangent) * curve;
  float flare = 2.0 * t - 1.0;
  float width = neck * (0.38 + 0.62 * flare * flare);
  float bridge = max(abs(across) - width, max(-along, along - reach));
  float softness = min(4.0, neck * 0.65);
  float blend = max(softness - abs(panel - bridge), 0.0) / max(softness, 0.01);
  return min(panel, bridge) - softness * blend * blend * 0.25;
}

MENU_VEC4 huxerui_backdrop(HuxerUIBackdropInput data) {
  MENU_VEC2 center = MENU_VEC2(huxerui_parameter(data, 0), huxerui_parameter(data, 1));
  MENU_VEC2 half_size = MENU_VEC2(huxerui_parameter(data, 2), huxerui_parameter(data, 3));
  MENU_VEC2 source = MENU_VEC2(huxerui_parameter(data, 4), huxerui_parameter(data, 5));
  MENU_VEC2 join = MENU_VEC2(huxerui_parameter(data, 6), huxerui_parameter(data, 7));
  float neck = huxerui_parameter(data, 8);
  MENU_VEC2 outward = MENU_VEC2(huxerui_parameter(data, 9), huxerui_parameter(data, 10));
  MENU_VEC2 p = data.position;
  float edge = popover_edge(p, center, half_size, source, join, outward, neck);
  MENU_VEC4 sharp = huxerui_sample_backdrop(data, p);
  if (edge >= 0.65) return sharp;
  float depth = max(-edge, 0.0);
  float rim = 1.0 - smoothstep(0.0, 8.0, depth);
  MENU_VEC4 glass = sharp;
  float reflection = 0.0;
  if (rim > 0.0) {
    MENU_VEC2 normal = MENU_VEC2(
        popover_edge(p + MENU_VEC2(0.7, 0.0), center, half_size, source, join, outward, neck) - edge,
        popover_edge(p + MENU_VEC2(0.0, 0.7), center, half_size, source, join, outward, neck) - edge);
    normal /= max(length(normal), 0.01);
    glass = huxerui_sample_backdrop(data, p + normal * (8.0 * rim * rim));
    reflection = rim * rim * (0.10 + 0.26 * max(dot(normal, MENU_VEC2(-0.55, -0.83)), 0.0));
  }
  glass.rgb += (MENU_VEC3(0.86, 0.96, 1.0) * glass.a - glass.rgb) * reflection;
  // The panel is tinted in CPU paint. Extend that tint onto the bridge outside the panel.
  if (neck > 0.01) {
    MENU_VEC3 tint = MENU_VEC3(huxerui_parameter(data, 11), huxerui_parameter(data, 12), huxerui_parameter(data, 13));
    float strength = smoothstep(-0.7, 0.7, panel_edge(p, center, half_size)) * huxerui_parameter(data, 14);
    glass.rgb += (tint * glass.a - glass.rgb) * strength;
  }
  // Fade in just outside the trigger so the root of the bridge leaves its glass untouched.
  float attachment = neck > 0.01 ? smoothstep(0.0, 1.7, dot(p - source, outward)) : 1.0;
  return sharp + (glass - sharp) * (1.0 - smoothstep(-0.65, 0.65, edge)) * attachment;
}
)";
    using Language = BackdropShader::Language;
    const auto glsl =
        std::string("\n#define MENU_VEC2 vec2\n#define MENU_VEC3 vec3\n#define MENU_VEC4 vec4\n").append(body);
    const auto hlsl_and_metal =
        std::string("\n#define MENU_VEC2 float2\n#define MENU_VEC3 float3\n#define MENU_VEC4 float4\n").append(body);
    return BackdropShader::FromSources(std::array{
        BackdropShader::Source{Language::GlslEs100, glsl},
        BackdropShader::Source{Language::GlslEs300, glsl},
        BackdropShader::Source{Language::Glsl, glsl},
        BackdropShader::Source{Language::Hlsl, hlsl_and_metal},
        BackdropShader::Source{Language::Metal, hlsl_and_metal},
    }, 15);
  }();
  const auto& panel = visual.panel;
  const std::array parameters{
      panel.x + panel.width * 0.5F - capture.x, panel.y + panel.height * 0.5F - capture.y,
      panel.width * 0.5F, panel.height * 0.5F,
      visual.source.x - capture.x, visual.source.y - capture.y, visual.join.x - capture.x, visual.join.y - capture.y,
      visual.neck, visual.outward.x, visual.outward.y,
      tint.red, tint.green, tint.blue, tint.alpha,
  };
  return BackdropFilter::FromShader(shader, parameters, {.outsets = EdgeInsets::All(8.0F)});
}

struct PopoverContentMotion {
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode&, const PopoverContentMotion& motion) : visual_(motion.visual) {}
    void Update(ViewNode&, const PopoverContentMotion& motion) { visual_ = motion.visual; }

    FrameResult OnFrame(ViewNode& node, const FrameInfo&) override {
      const auto bounds = node.Bounds();
      const auto panel = visual_->panel;
      const auto scale = visual_->content_scale;
      return {.presentation_transform = {
          .m11 = scale,
          .m22 = scale,
          .translate_x = panel.x + (panel.width - bounds.width * scale) * 0.5F,
          .translate_y = panel.y + (panel.height - bounds.height * scale) * 0.5F,
      }};
    }

  private:
    std::shared_ptr<PopoverVisual> visual_;
  };

  std::shared_ptr<PopoverVisual> visual;
  bool operator==(const PopoverContentMotion&) const = default;
};

struct PopoverMotion {
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode& node, const PopoverMotion& motion)
        : tasks_(motion.tasks), anchor_(motion.anchor), visual_(motion.visual), style_(motion.style),
          vertical_(motion.vertical) {
      if (visual_) {
        scale_.Set(0.0F);
        scale_.AnimateTo(1.0F, TweenSpec{.duration = 0.52, .easing = Easing::Linear});
      } else {
        scale_.AnimateTo(1.0F, SpringSpec{.stiffness = 490.0F, .damping_ratio = 0.48F});
      }
      Update(node, motion);
    }

    void Update(ViewNode&, const PopoverMotion& motion) {
      if (style_ != motion.style) {
        style_ = motion.style;
        if (visual_) InvalidatePaint(PaintInvalidation::Content);
      }
      if (closing_ || !motion.finish) return;
      closing_ = true;
      finish_ = motion.finish;
      if (visual_) {
        // An early cancel retracts from the geometry that was actually presented.
        closing_start_ = *visual_;
        scale_.Set(0.0F);
        scale_.AnimateTo(1.0F, TweenSpec{.duration = 0.34, .easing = Easing::Linear});
      } else {
        scale_.AnimateTo(0.34F, TweenSpec{.duration = 0.23, .easing = CubicBezierCurve{0.34F, -0.68F, 0.62F, 1.0F}});
      }
    }

    FrameResult OnFrame(ViewNode& node, const FrameInfo& frame) override {
      const auto motion = scale_.Advance(frame);
      if (finish_ && !motion.needs_frame) {
        // Run dismissal and the caller's action after the current frame callback.
        tasks_.Post(std::exchange(finish_, {}));
      }
      if (visual_) {
        phase_ = frame.reduced_motion ? 1.0F : scale_.Value();
        if (UpdateVisual(node.Bounds())) InvalidatePaint(PaintInvalidation::Content);
        return {.needs_frame = motion.needs_frame};
      }
      if (frame.reduced_motion) return {};

      const auto bounds = node.Bounds();
      const float x = scale_.Value();
      const float y = 1.0F - 1.22F * (1.0F - x);
      return {
          .needs_frame = motion.needs_frame,
          .presentation_transform = {
              .m11 = x,
              .m22 = y,
              .translate_x = (1.0F - x) * bounds.width * 0.20F,
              .translate_y = (1.0F - y) * bounds.height * 0.12F,
          },
      };
    }

    PaintInvalidation PrepareGeometry(ViewNode& node, TextMeasurer&) override {
      if (!visual_) return PaintInvalidation::None;
      const Rect bounds = node.Bounds();
      if (!anchor_->IsEmpty()) {
        const Rect anchor = *anchor_;
        const Point center{anchor.x + anchor.width * 0.5F, anchor.y + anchor.height * 0.5F};
        if (const auto local = node.WindowToLocal(center)) {
          const float middle = vertical_ ? bounds.height * 0.5F : bounds.width * 0.5F;
          const float sign = (vertical_ ? local->y : local->x) < middle ? 1.0F : -1.0F;
          outward_ = vertical_ ? Point{0.0F, sign} : Point{sign, 0.0F};
          source_ = {local->x + outward_.x * anchor.width * 0.5F, local->y + outward_.y * anchor.height * 0.5F};
        }
      }
      return UpdateVisual(bounds) ? PaintInvalidation::Content : PaintInvalidation::None;
    }

    void PaintBehindContent(const ViewNode&, PaintContext& paint) const override {
      if (!visual_ || visual_->panel.IsEmpty()) return;
      const auto& visual = *visual_;
      const auto panel = visual.panel;
      const auto radii = CornerRadii{std::min(20.0F, 0.5F * std::min(panel.width, panel.height))};
      paint.DrawShadow(panel, Color::Rgb(1, 7, 19, 0.18F * visual.content_scale), {}, 9.0F, 0.0F, radii);
      auto fill = style_.tint;
      switch (style_.backdrop) {
      case GlassBackdropMode::Refraction:
        PaintRefraction(paint, visual);
        break;
      case GlassBackdropMode::Blur:
        paint.DrawBackdrop(panel, BackdropFilter::GaussianBlur(popover_optics.blur_sigma), radii);
        break;
      case GlassBackdropMode::Solid:
        fill = style_.solid_fill;
        fill.alpha = 1.0F;
        break;
      }
      paint.DrawRect(panel, fill, radii);
      if (style_.backdrop != GlassBackdropMode::Refraction || visual.neck <= 0.01F) {
        paint.DrawBorder(panel, style_.border, StrokeStyle{.width = 0.8F}, radii);
      }
    }

  private:
    void PaintRefraction(PaintContext& paint, const PopoverVisual& visual) const {
      const auto panel = visual.panel;
      Rect capture{panel.x - 1.0F, panel.y - 1.0F, panel.width + 2.0F, panel.height + 2.0F};
      if (visual.neck > 0.01F) {
        const float margin = visual.neck * 1.2F + 2.0F;
        const float left = std::min(capture.x, std::min(visual.source.x, visual.join.x) - margin);
        const float top = std::min(capture.y, std::min(visual.source.y, visual.join.y) - margin);
        const float right = std::max(capture.x + capture.width, std::max(visual.source.x, visual.join.x) + margin);
        const float bottom = std::max(capture.y + capture.height, std::max(visual.source.y, visual.join.y) + margin);
        capture = {left, top, right - left, bottom - top};
      }
      paint.DrawBackdrop(capture, PopoverGlass(visual, capture, style_.tint));
    }

    bool UpdateVisual(Rect bounds) {
      if (bounds.IsEmpty()) return false;
      const float phase = std::clamp(phase_, 0.0F, 1.0F);
      const PopoverVisual next = closing_ ? ClosingVisual(bounds, phase) : OpeningVisual(bounds, phase);
      if (*visual_ == next) return false;
      *visual_ = next;
      return true;
    }

    PopoverVisual OpeningVisual(Rect bounds, float phase) const {
      const float swell = std::sin(3.14159265F * std::clamp((phase - 0.72F) / 0.28F, 0.0F, 1.0F));
      const float scale = std::lerp(0.12F, 1.0F, SmoothProgress(0.07F, 0.91F, phase)) + 0.032F * swell;
      const Size size{bounds.width * scale, bounds.height * scale};
      Point center{bounds.width * 0.5F, bounds.height * 0.5F};
      const auto source = source_.value_or(center);
      const float half_extent = vertical_ ? center.y : center.x;
      const float settled_distance = outward_.x * (center.x - source.x) + outward_.y * (center.y - source.y);
      const bool can_attach = source_.has_value() && settled_distance >= half_extent - 0.01F;
      if (can_attach) {
        const float travel = SmoothProgress(0.03F, 0.73F, phase);
        center.x = std::lerp(source.x + outward_.x * size.width * 0.5F, center.x, travel);
        center.y = std::lerp(source.y + outward_.y * size.height * 0.5F, center.y, travel);
        const float distance = outward_.x * (center.x - source.x) + outward_.y * (center.y - source.y);
        const float clearance = std::max(0.0F, half_extent * scale - distance);
        center.x += outward_.x * clearance;
        center.y += outward_.y * clearance;
      }
      PopoverVisual next{
          .panel = {center.x - size.width * 0.5F, center.y - size.height * 0.5F, size.width, size.height},
          .content_scale = std::max(0.01F, scale * SmoothProgress(0.39F, 0.84F, phase)),
      };
      const float neck = 11.0F * SmoothProgress(0.0F, 0.16F, phase) * (1.0F - SmoothProgress(0.46F, 0.82F, phase));
      if (can_attach) Connect(next, source, center, neck);
      return next;
    }

    PopoverVisual ClosingVisual(Rect bounds, float phase) const {
      const auto& start = closing_start_;
      if (start.panel.IsEmpty() || phase >= 1.0F) return {};

      const float across = 1.0F - SmoothProgress(0.03F, 0.96F, phase);
      const float along = 1.0F - SmoothProgress(0.16F, 1.0F, phase);
      const Size size{start.panel.width * (vertical_ ? across : along),
                      start.panel.height * (vertical_ ? along : across)};
      Point center{start.panel.x + start.panel.width * 0.5F, start.panel.y + start.panel.height * 0.5F};
      const auto source = source_.value_or(center);
      const float half_extent = (vertical_ ? size.height : size.width) * 0.5F;
      const float distance = outward_.x * (center.x - source.x) + outward_.y * (center.y - source.y);
      const float start_extent = (vertical_ ? start.panel.height : start.panel.width) * 0.5F;
      const bool can_attach = source_.has_value() && distance >= start_extent - 0.01F;
      float neck = 0.0F;
      if (can_attach) {
        const float travel = SmoothProgress(0.07F, 0.93F, phase);
        center.x = std::lerp(center.x, source.x + outward_.x * half_extent, travel);
        center.y = std::lerp(center.y, source.y + outward_.y * half_extent, travel);
        // Let the panel approach the trigger before forming a neck across the remaining gap.
        const float gap = (distance - half_extent) * (1.0F - travel);
        const float cross_extent = (vertical_ ? size.width : size.height) * 0.5F;
        const float reaching = SmoothProgress(0.28F, 0.62F, phase) * (1.0F - SmoothProgress(3.0F, 17.0F, gap));
        neck = std::max(start.neck * (1.0F - SmoothProgress(0.0F, 0.30F, phase)),
                        std::min(9.0F, cross_extent * 0.67F) * reaching);
      }
      const float content_scale = start.content_scale * (1.0F - SmoothProgress(0.0F, 0.45F, phase));
      const float content_fit = std::min(size.width / bounds.width, size.height / bounds.height);
      PopoverVisual next{
          .panel = {center.x - size.width * 0.5F, center.y - size.height * 0.5F, size.width, size.height},
          .content_scale = std::max(0.01F, std::min(content_scale, content_fit)),
      };
      if (can_attach) Connect(next, source, center, neck);
      return next;
    }

    void Connect(PopoverVisual& visual, Point source, Point center, float neck) const {
      if (neck <= 0.01F) return;
      const float reach = 0.76F * (vertical_ ? visual.panel.height : visual.panel.width) * 0.5F;
      visual.source = source;
      visual.join = {center.x - outward_.x * reach, center.y - outward_.y * reach};
      visual.outward = outward_;
      visual.neck = neck;
    }

    TaskScope tasks_;
    std::shared_ptr<const Rect> anchor_;
    std::shared_ptr<PopoverVisual> visual_;
    GlassStyle style_;
    MotionController scale_{0.54F};
    std::function<void()> finish_;
    PopoverVisual closing_start_;
    std::optional<Point> source_;
    Point outward_;
    float phase_ = 0.0F;
    bool vertical_;
    bool closing_ = false;
  };

  TaskScope tasks;
  std::function<void()> finish;
  std::shared_ptr<const Rect> anchor;
  std::shared_ptr<PopoverVisual> visual;
  GlassStyle style;
  bool vertical = true;

  bool operator==(const PopoverMotion& other) const {
    return anchor == other.anchor && visual == other.visual && style == other.style && vertical == other.vertical &&
           static_cast<bool>(finish) == static_cast<bool>(other.finish);
  }
};

[[huxerui::composable]]
View GlassMenuContent(GlassPopoverContext popover, const std::vector<GlassMenuItem>& items) {
  const auto& style = UseEnvironment<GlassStyle>();
  auto disabled = style.foreground;
  disabled.alpha *= 0.55F;
  auto pressed = style.hover;
  pressed.alpha = std::min(1.0F, pressed.alpha * 2.0F);

  std::vector<ViewHandle> targets;
  targets.reserve(items.size());
  for (std::size_t index = 0; index < items.size(); ++index) targets.push_back(UseViewHandle());

  const auto adjacent = [&](std::size_t index, bool reverse) {
    const auto count = items.size();
    for (std::size_t step = 1; step < count; ++step) {
      const auto next = reverse ? (index + count - step) % count : (index + step) % count;
      if (items[next].enabled) return targets[next];
    }
    return targets[index];
  };

  std::vector<View> rows;
  rows.reserve(items.size());
  for (std::size_t index = 0; index < items.size(); ++index) {
    const auto& item = items[index];
    rows.push_back(Row {
      Text(item.label).LineLimit(1).With(
          Foreground(item.enabled ? style.foreground : disabled)
      ),
    }.OnClick([popover, action = item.on_click] {
      popover.Dismiss(action);
    }).On<ViewEvents::KeyDown>([above = adjacent(index, true), below = adjacent(index, false)](const KeyEvent& key) {
      if (key.key == Key::ArrowUp) return above.RequestFocus(true);
      if (key.key == Key::ArrowDown) return below.RequestFocus(true);
      return false;
    }).With(
        targets[index],
        Enabled{item.enabled},
        Focusable(true),
        Frame{.height = 44.0F},
        Padding(EdgeInsets::Symmetric(11.0F, 0.0F)),
        CrossAlign(CrossAxisAlignment::Center),
        CornerRadius(13.0F),
        Indication{
            .focus = IndicationLayer{.border = Border{.color = style.focus, .width = 2.0F}},
            .hover = IndicationLayer{.fill = style.hover},
            .press = IndicationLayer{.fill = pressed},
        },
        Semantics{
            .role = SemanticRole::MenuItem,
            .label = item.label,
            .descendants = SemanticDescendantPolicy::Exclude,
        }
    ));
  }
  return Column(std::move(rows)).With(
      Frame{.min_width = 204.0F},
      Padding(6.0F),
      Spacing(2.0F),
      CrossAlign(CrossAxisAlignment::Stretch),
      Semantics{.role = SemanticRole::Menu}
  );
}

[[huxerui::composable]]
View GlassPopoverContent(
    PopupContext popup,
    const GlassPopoverFactory& content,
    const DismissalState& dismissal,
    const std::shared_ptr<const Rect>& anchor,
    bool vertical
) {
  const DismissalState close = dismissal ? dismissal : UseState(std::make_shared<State<PopoverDismissal>>(PopoverDismissal{}));
  const PopoverDismissal& request = *close;
  std::function<void()> finish;
  if (request.requested) {
    finish = [popup, action = request.action] {
      if (popup.Dismiss() && action) action();
    };
  }

  const auto& style = UseEnvironment<GlassStyle>();
  const auto tasks = UseTaskScope();
  auto body = Stack {
    content(GlassPopoverAccess::Create(popup.Id(), [weak_close = std::weak_ptr(close)](std::function<void()> action) {
      if (const auto state = weak_close.lock()) RequestPopoverDismissal(*state, std::move(action));
    })),
  };
  if (anchor) {
    const std::shared_ptr<PopoverVisual> visual = UseState(std::make_shared<PopoverVisual>());
    // Anchor coordinates belong to the parent, separate from the animated content transform.
    View animated_body = std::move(body).With(PopoverContentMotion{visual});
    return Stack{std::move(animated_body)}.With(
        Foreground(style.foreground), PopoverMotion{tasks, std::move(finish), anchor, visual, style, vertical}
    );
  }
  return std::move(body).With(
      GlassSurface{.optics = popover_optics, .use_theme_tint = true},
      Foreground(style.foreground),
      CornerRadius(20.0F),
      Shadow{Color::Rgb(1, 7, 19, 0.30F), {}, 12.0F, 0.0F},
      PopoverMotion{tasks, std::move(finish), {}, {}, style}
  );
}

GlassPopoverFactory MakeGlassMenuContent(std::vector<GlassMenuItem> items) {
  if (items.empty() || std::ranges::any_of(items, [](const GlassMenuItem& item) {
        return item.enabled && !item.on_click;
      })) {
    throw std::invalid_argument("HuxerUI LiquidGlass menu requires items and callbacks for enabled items");
  }
  return [items = std::move(items)](GlassPopoverContext popover) {
    return GlassMenuContent(std::move(popover), items);
  };
}

PopupFactory MakeGlassPopover(
    GlassPopoverFactory content,
    DismissalState dismissal = {},
    std::shared_ptr<const Rect> anchor = {},
    bool vertical = true
) {
  if (!content) throw std::invalid_argument("HuxerUI LiquidGlass popover requires a content factory");
  return [content = std::move(content),
          dismissal = std::move(dismissal),
          anchor = std::move(anchor), vertical](PopupContext popup) {
    return GlassPopoverContent(std::move(popup), content, dismissal, anchor, vertical);
  };
}

LayerId ShowPopover(
    const PopupHandle& popup,
    const ViewHandle& target,
    GlassPopoverFactory content,
    PopupOptions options,
    std::shared_ptr<const Rect> anchor
) {
  const auto dismissal = std::make_shared<State<PopoverDismissal>>(PopoverDismissal{});
  if (!options.on_dismiss_request) {
    options.on_dismiss_request = [dismissal] { RequestPopoverDismissal(*dismissal); };
  }
  const auto side = options.placement.side;
  auto factory = MakeGlassPopover(
      std::move(content), dismissal, std::move(anchor), side == AnchorSide::Above || side == AnchorSide::Below
  );
  return popup.Show(target, std::move(factory), std::move(options));
}

} // namespace

GlassPopoverContext::GlassPopoverContext(LayerId id, std::function<void(std::function<void()>)> dismiss)
    : id_(id), dismiss_(std::move(dismiss)) {}

void GlassPopoverContext::Dismiss(std::function<void()> on_dismissed) const {
  if (dismiss_) dismiss_(std::move(on_dismissed));
}

PopupFactory GlassPopover(GlassPopoverFactory content) {
  return MakeGlassPopover(std::move(content));
}

PopupFactory GlassMenu(std::vector<GlassMenuItem> items) {
  return GlassPopover(MakeGlassMenuContent(std::move(items)));
}

GlassPopoverAnchor::GlassPopoverAnchor(ViewHandle target, std::shared_ptr<Rect> bounds)
    : target_(std::move(target)), bounds_(std::move(bounds)) {}

void GlassPopoverAnchor::Configure(ModifierContext& context) const {
  context.Apply(target_);
}

GlassPopoverAnchor::Extension::Extension(ViewNode&, const GlassPopoverAnchor& anchor) : bounds_(anchor.bounds_) {}

void GlassPopoverAnchor::Extension::Update(ViewNode&, const GlassPopoverAnchor& anchor) {
  bounds_ = anchor.bounds_;
}

NodeExtension::PaintInvalidation GlassPopoverAnchor::Extension::PrepareGeometry(ViewNode& node, TextMeasurer&) {
  *bounds_ = node.PresentationBounds();
  return PaintInvalidation::None;
}

GlassPopoverAnchor UseGlassPopoverAnchor() {
  return GlassPopoverAnchor(UseViewHandle(), UseState(std::make_shared<Rect>()));
}

LayerId ShowGlassPopover(
    const PopupHandle& popup, const ViewHandle& anchor, GlassPopoverFactory content, PopupOptions options
) {
  return ShowPopover(popup, anchor, std::move(content), std::move(options), {});
}

LayerId ShowGlassPopover(
    const PopupHandle& popup, const GlassPopoverAnchor& anchor, GlassPopoverFactory content, PopupOptions options
) {
  return ShowPopover(popup, anchor.target_, std::move(content), std::move(options), anchor.bounds_);
}

LayerId ShowGlassMenu(
    const PopupHandle& popup, const ViewHandle& anchor, std::vector<GlassMenuItem> items, PopupOptions options
) {
  return ShowGlassPopover(popup, anchor, MakeGlassMenuContent(std::move(items)), std::move(options));
}

LayerId ShowGlassMenu(
    const PopupHandle& popup, const GlassPopoverAnchor& anchor, std::vector<GlassMenuItem> items, PopupOptions options
) {
  return ShowGlassPopover(popup, anchor, MakeGlassMenuContent(std::move(items)), std::move(options));
}

} // namespace huxerui::liquidglass
