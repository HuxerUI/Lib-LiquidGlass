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
#include <huxerui/scroll.h>
#include <huxerui/semantics.h>
#include <huxerui/state.h>
#include <huxerui/task.h>
#include <huxerui/theme.h>

namespace huxerui::liquidglass {

struct GlassPopoverAccess {
  static GlassPopoverContext Create(LayerId id, std::function<void(std::function<void()>)> dismiss) {
    return GlassPopoverContext(id, std::move(dismiss));
  }
};

namespace {

constexpr float popover_blur_sigma = 5.5F;
constexpr SpringSpec open_spring{.stiffness = 430.0F, .damping_ratio = 1.0F};
constexpr SpringSpec close_spring{.stiffness = 940.0F, .damping_ratio = 1.0F};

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
  Point outward{0, 1};
  float root = 0.0F;
  float foot = 0.0F;
  float clearance = 0.0F;
  float neck = 0.0F;
  float indentation = 0.0F;
  float radius = 0.0F;
  float visibility = 1.0F;
  float content_scale = 0.01F;

  bool operator==(const PopoverVisual&) const = default;
};

float SmoothProgress(float start, float end, float value) {
  const float t = std::clamp((value - start) / (end - start), 0.0F, 1.0F);
  return t * t * (3.0F - 2.0F * t);
}

Path PopoverOutline(const PopoverVisual& visual, Path* panel_rim) {
  const Rect panel = visual.panel;
  const Point axis = visual.outward;
  const Point tangent{axis.y, -axis.x};
  const float half = 0.5F * (axis.y != 0 ? panel.width : panel.height);
  const float length = axis.y != 0 ? panel.height : panel.width;
  const auto point = [&](float across, float along) -> Point {
    return {panel.x + panel.width * 0.5F + tangent.x * across + axis.x * (along - length * 0.5F),
            panel.y + panel.height * 0.5F + tangent.y * across + axis.y * (along - length * 0.5F)};
  };
  const float r = visual.radius;
  const Size corner{r, r};
  const auto bridge = [&](float t, float width) {
    return point(std::lerp(visual.root, visual.foot, t) + width, (t - 1.0F) * visual.clearance);
  };
  // As the mouth narrows, the opposing elliptical walls meet at the waist and split into two lobes.
  const float sine = std::min(1.0F, visual.neck / visual.indentation);
  const float cosine = std::sqrt(1.0F - sine * sine);
  const float k = (4.0F / 3.0F) * std::tan(0.25F * std::asin(sine));
  const float end = (1.0F - cosine) * 0.5F;
  const float waist = std::max(0.0F, visual.neck - visual.indentation);
  const auto wall = [&](float side, bool at_panel) {
    const auto at = [&](float t, float width) { return bridge(at_panel ? 1.0F - t : t, side * width); };
    return std::array{
        at(0, visual.neck), at(0, visual.neck - k * visual.indentation),
        at(end - 0.5F * k * sine, waist + k * visual.indentation * cosine), at(end, waist)};
  };
  const auto root_right = wall(1, false);
  const auto root_left = wall(-1, false);
  const auto foot_right = wall(1, true);
  const auto foot_left = wall(-1, true);
  Path outline;
  outline.MoveTo(root_right[0]).CubicTo(root_right[1], root_right[2], root_right[3]);
  if (waist <= 0.0F) {
    outline.CubicTo(root_left[2], root_left[1], root_left[0]);
    outline.MoveTo(foot_right[3]);
  }
  const auto around_panel = [&](Path& path) {
    path.LineTo(point(half - r, 0)).ArcTo(corner, 0, ArcSize::Small, ArcDirection::Clockwise, point(half, r))
        .LineTo(point(half, length - r)).ArcTo(corner, 0, ArcSize::Small, ArcDirection::Clockwise, point(half - r, length))
        .LineTo(point(-half + r, length)).ArcTo(corner, 0, ArcSize::Small, ArcDirection::Clockwise, point(-half, length - r))
        .LineTo(point(-half, r)).ArcTo(corner, 0, ArcSize::Small, ArcDirection::Clockwise, point(-half + r, 0))
        .LineTo(foot_left[0]);
  };
  if (panel_rim) around_panel(panel_rim->MoveTo(foot_right[0]));
  around_panel(outline.CubicTo(foot_right[2], foot_right[1], foot_right[0]));
  outline.CubicTo(foot_left[1], foot_left[2], foot_left[3]);
  if (waist <= 0.0F) outline.Close();
  else outline.CubicTo(root_left[2], root_left[1], root_left[0]);
  return outline;
}

BackdropFilter PopoverGlass(const PopoverVisual& visual, Rect capture, bool blur) {
  static const auto shader = [] {
    constexpr auto body = R"(
float popover_edge(MENU_VEC2 position, MENU_VEC2 half_size, float radius,
                   MENU_VEC2 outward, MENU_VEC4 bridge, float indentation) {
  MENU_VEC2 corner = abs(position) - half_size + MENU_VEC2(radius, radius);
  float panel = length(max(corner, MENU_VEC2(0.0, 0.0))) + min(max(corner.x, corner.y), 0.0) - radius;
  float neck = bridge.w;
  if (neck <= 0.0) return panel;
  float along = dot(position, outward) + dot(half_size, abs(outward));
  float t = clamp(1.0 + along / max(bridge.z, 0.01), 0.0, 1.0);
  float across = dot(position, MENU_VEC2(outward.y, -outward.x)) - (bridge.x + (bridge.y - bridge.x) * t);
  float width = neck - indentation * sqrt(max(0.0, 4.0 * t * (1.0 - t)));
  float wall = max(abs(across) - width, along - radius);
  float softness = min(4.0, neck * 0.65);
  float blend = max(softness - abs(panel - wall), 0.0) / max(softness, 0.01);
  return min(panel, wall) - 0.25 * softness * blend * blend;
}

MENU_VEC4 huxerui_backdrop(HuxerUIBackdropInput data) {
  MENU_VEC2 center = MENU_VEC2(huxerui_parameter(data, 0), huxerui_parameter(data, 1));
  MENU_VEC2 half_size = MENU_VEC2(huxerui_parameter(data, 2), huxerui_parameter(data, 3));
  MENU_VEC2 outward = MENU_VEC2(huxerui_parameter(data, 4), huxerui_parameter(data, 5));
  MENU_VEC4 bridge = MENU_VEC4(huxerui_parameter(data, 6), huxerui_parameter(data, 7),
                               huxerui_parameter(data, 8), huxerui_parameter(data, 9));
  float indentation = huxerui_parameter(data, 10);
  float radius = huxerui_parameter(data, 11);
  MENU_VEC2 p = data.position;
  MENU_VEC2 local = p - center;
  float edge = popover_edge(local, half_size, radius, outward, bridge, indentation);
  MENU_VEC4 sharp = huxerui_sample_backdrop(data, p);
  if (edge >= 0.65) return sharp;
  float from_root = dot(local, outward) + dot(half_size, abs(outward)) + bridge.z;
  float attachment = bridge.w > 0.0 ? smoothstep(0.0, 1.7, from_root) : 1.0;
  float coverage = (1.0 - smoothstep(-0.65, 0.65, edge)) * attachment * huxerui_parameter(data, 12);
  if (huxerui_parameter(data, 13) > 0.5) {
    return sharp + (huxerui_sample_blurred_backdrop(data, p) - sharp) * coverage;
  }
  float depth = max(-edge, 0.0);
  float thickness = clamp(min(half_size.x, half_size.y) * 0.45, 1.0, 11.0);
  float rim = 1.0 - smoothstep(0.0, thickness, depth);
  MENU_VEC4 glass = sharp;
  float reflection = 0.0;
  if (rim > 0.0) {
    MENU_VEC2 normal = MENU_VEC2(
        popover_edge(local + MENU_VEC2(0.7, 0.0), half_size, radius, outward, bridge, indentation) - edge,
        popover_edge(local + MENU_VEC2(0.0, 0.7), half_size, radius, outward, bridge, indentation) - edge);
    normal /= max(length(normal), 0.01);
    glass = huxerui_sample_backdrop(data, p + normal * (thickness * rim * rim));
    reflection = rim * rim * (0.12 + 0.44 * max(dot(normal, MENU_VEC2(-0.55, -0.83)), 0.0));
  }
  glass.rgb += (MENU_VEC3(0.86, 0.96, 1.0) * glass.a - glass.rgb) * reflection;
  return sharp + (glass - sharp) * coverage;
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
    }, 14);
  }();
  const auto& panel = visual.panel;
  const std::array parameters{
      panel.x + panel.width * 0.5F - capture.x, panel.y + panel.height * 0.5F - capture.y,
      panel.width * 0.5F, panel.height * 0.5F,
      visual.outward.x, visual.outward.y, visual.root, visual.foot, visual.clearance, visual.neck, visual.indentation, visual.radius,
      visual.visibility, blur ? 1.0F : 0.0F,
  };
  return BackdropFilter::FromShader(shader, parameters, {.outsets = EdgeInsets::All(blur ? 0.0F : 11.0F),
                                                          .blur_sigma = blur ? popover_blur_sigma : 0.0F});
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
          reveal_([ready = motion.content_ready] { ready = true; }),
          vertical_(motion.vertical) {
      progress_.AnimateTo(1.0F, open_spring);
      Update(node, motion);
    }

    void Update(ViewNode&, const PopoverMotion& motion) {
      if (style_ != motion.style) {
        style_ = motion.style;
        InvalidatePaint(PaintInvalidation::Content);
      }
      if (closing_ || !motion.finish) return;
      closing_ = true;
      merge_start_ = std::clamp(progress_.Value(), 0.001F, 0.25F);
      finish_ = motion.finish;
      progress_.AnimateTo(0.0F, close_spring);
    }

    FrameResult OnFrame(ViewNode& node, const FrameInfo& frame) override {
      const auto motion = progress_.Advance(frame);
      if (UpdateVisual(node.Bounds())) InvalidatePaint(PaintInvalidation::Content);
      if (!closing_ && reveal_ && visual_->content_scale >= 0.83F) tasks_.Post(std::exchange(reveal_, {}));
      if (finish_ && (!motion.needs_frame || visual_->panel.IsEmpty())) {
        // Run dismissal and the caller's action after the current frame callback.
        tasks_.Post(std::exchange(finish_, {}));
      }
      return {.needs_frame = motion.needs_frame};
    }

    PaintInvalidation PrepareGeometry(ViewNode& node, TextMeasurer&) override {
      const Rect bounds = node.Bounds();
      source_.reset();
      if (anchor_ && !anchor_->IsEmpty()) {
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
      if (visual_->panel.IsEmpty()) return;
      const auto& visual = *visual_;
      const auto panel = visual.panel;
      const CornerRadii radii{visual.radius};
      const bool joined = visual.neck > 0.0F;
      const bool refracting = style_.backdrop == GlassBackdropMode::Refraction;
      Path outline, panel_rim;
      if (joined) outline = PopoverOutline(visual, refracting ? &panel_rim : nullptr);
      const float shadow_alpha = 0.18F * visual.content_scale * SmoothProgress(0.17F, 0.52F, visual.content_scale);
      if (shadow_alpha >= 1.0F / 255.0F) {
        paint.DrawShadow(panel, Color::Rgb(1, 7, 19, shadow_alpha), {}, 9.0F, 0.0F, radii);
      }
      auto fill = style_.tint;
      if (style_.backdrop == GlassBackdropMode::Solid) {
        fill = style_.solid_fill;
        fill.alpha = visual.visibility;
      } else {
        fill.alpha *= std::lerp(0.55F, 1.0F, visual.content_scale) * visual.visibility;
        const Rect capture = joined ? outline.Bounds() : panel;
#if defined(__ANDROID__)
        // A path clip around a backdrop makes Android replay the entire scene into a bitmap.
        constexpr bool clip_backdrop = false;
#else
        const bool clip_backdrop = joined;
#endif
        const bool mask_blur = !refracting && ((joined && !clip_backdrop) || visual.visibility < 1.0F);
        const auto filter = refracting || mask_blur
            ? PopoverGlass(visual, capture, !refracting) : BackdropFilter::GaussianBlur(popover_blur_sigma);
        if (clip_backdrop) paint.PushPathClip(outline);
        paint.DrawBackdrop(capture, filter, joined ? CornerRadii{} : radii);
        if (clip_backdrop) paint.PopClip();
      }
      auto border = style_.border;
      border.alpha *= SmoothProgress(0.25F, 1.0F, visual.visibility);
      if (joined) {
        paint.FillPath(outline, fill);
        paint.StrokePath(refracting ? std::move(panel_rim) : std::move(outline), border, StrokeStyle{.width = 0.8F});
      } else {
        paint.DrawRect(panel, fill, radii);
        paint.DrawBorder(panel, border, StrokeStyle{.width = 0.8F}, radii);
      }
    }

  private:
    bool UpdateVisual(Rect bounds) {
      if (bounds.IsEmpty()) return false;
      const PopoverVisual next = VisualAt(bounds, progress_.Value());
      if (*visual_ == next) return false;
      *visual_ = next;
      return true;
    }

    PopoverVisual VisualAt(Rect bounds, float phase) const {
      if (phase <= 0.0F) return {};
      const float cross = vertical_ ? bounds.width : bounds.height;
      const float along = vertical_ ? bounds.height : bounds.width;
      const float progress = std::clamp(phase, 0.0F, 1.0F);
      const float depth = progress * std::lerp(0.68F, 1.0F, progress);
      const float length = along * depth;
      if (closing_ && length < 0.45F) return {};
      const float trigger_width = source_ ? (vertical_ ? anchor_->width : anchor_->height) : 0.0F;
      const float lip = std::min(cross, 0.72F * std::min(trigger_width, 68.0F));
      const float visibility = closing_ && source_ ? SmoothProgress(0.0F, merge_start_, progress) : 1.0F;
      const float spread = std::lerp(lip, cross, progress);
      // Let the last sliver contract into its contact point before the layer is removed.
      const float breadth = std::lerp(std::min(length, spread), spread, visibility * visibility);
      const Size size = vertical_ ? Size{breadth, length} : Size{length, breadth};
      const float round = 0.5F * std::min(breadth, length);
      PopoverVisual visual{
          .outward = source_ ? outward_ : Point{0, 1},
          .radius = std::min(round, std::lerp(13.0F, 20.0F, depth)),
          .visibility = visibility, .content_scale = std::max(0.01F, depth),
      };
      Point center{bounds.width * 0.5F, bounds.height * 0.5F};
      if (source_) {
        const Point axis = outward_;
        const Point tangent{axis.y, -axis.x};
        const Point delta{center.x - source_->x, center.y - source_->y};
        const float gap = delta.x * axis.x + delta.y * axis.y - along * 0.5F;
        if (gap >= -0.01F) {
          const float drift = (delta.x * tangent.x + delta.y * tangent.y) * progress * visibility;
          const float tension = 4.0F * depth * (1.0F - depth);
          const float clearance = (gap * depth + std::min(7.0F, along * 0.08F) * tension) * visibility;
          const float distance = clearance + length * 0.5F;
          center = {source_->x + axis.x * distance + tangent.x * drift,
                    source_->y + axis.y * distance + tangent.y * drift};
          const float straight = breadth * 0.5F - visual.radius;
          const float max_neck = std::min({11.0F, trigger_width * 0.34F, straight});
          const float neck = max_neck * (1.0F - SmoothProgress(0.46F, 0.91F, progress)) *
                             (1.0F - SmoothProgress(16.0F, 32.0F, clearance));
          const float root = -drift;
          const float slip_limit = 0.4F * std::max(0.0F, clearance);
          const float slip = std::clamp(0.13F * drift, -slip_limit, slip_limit);
          const float foot = std::clamp(root + slip, -straight + neck, straight - neck);
          const float width = neck * (1.0F - SmoothProgress(24.0F, 48.0F, std::abs(foot - root)));
          if (width > 0.12F && clearance > 0.01F) {
            visual.root = root;
            visual.foot = foot;
            visual.clearance = clearance;
            visual.neck = width;
            visual.indentation = 0.62F * max_neck;
          }
        }
      }
      visual.panel = {center.x - size.width * 0.5F, center.y - size.height * 0.5F, size.width, size.height};
      return visual;
    }

    TaskScope tasks_;
    std::shared_ptr<const Rect> anchor_;
    std::shared_ptr<PopoverVisual> visual_;
    GlassStyle style_;
    MotionController progress_{0.0F};
    std::function<void()> reveal_;
    std::function<void()> finish_;
    std::optional<Point> source_;
    Point outward_;
    bool vertical_;
    bool closing_ = false;
    float merge_start_ = 0.25F;
  };

  TaskScope tasks;
  State<bool> content_ready;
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

struct PopoverBody {
  GlassPopoverFactory build;
  bool text_only = false;
};

[[huxerui::composable]]
View GlassPopoverContent(
    PopupContext popup,
    const PopoverBody& content,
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
    content.build(GlassPopoverAccess::Create(popup.Id(), [weak_close = std::weak_ptr(close)](std::function<void()> action) {
      if (const auto state = weak_close.lock()) RequestPopoverDismissal(*state, std::move(action));
    })),
  };
  const std::shared_ptr<PopoverVisual> visual = UseState(std::make_shared<PopoverVisual>());
  const auto ready = UseState(false);
  const bool reveal = !request.requested && (ready || UseTheme().motion.reduced_motion);
  Opacity ink{AnimateTo(reveal ? 1.0F : 0.0F,
      TweenSpec{.duration = reveal ? 0.09 : 0.055, .easing = Easing::EaseOut})};
#if defined(__ANDROID__)
  // Fractional subtree opacity isolates nested glass controls from the GPU backdrop pass.
  if (!content.text_only && style.backdrop != GlassBackdropMode::Solid) ink = Opacity{reveal ? 1.0F : 0.0F};
#endif
  // Keep the measured trigger separate from the moving content and its hit targets.
  View animated_body = std::move(body).With(PopoverContentMotion{visual}, ink);
  return Stack{std::move(animated_body)}.With(
      Foreground(style.foreground), PopoverMotion{tasks, ready, std::move(finish), anchor, visual, style, vertical}
  );
}

PopoverBody MakeGlassMenuContent(std::vector<GlassMenuItem> items) {
  if (items.empty() || std::ranges::any_of(items, [](const GlassMenuItem& item) {
        return item.enabled && !item.on_click;
      })) {
    throw std::invalid_argument("HuxerUI LiquidGlass menu requires items and callbacks for enabled items");
  }
  return {.build = [items = std::move(items)](GlassPopoverContext popover) {
    return GlassMenuContent(std::move(popover), items);
  }, .text_only = true};
}

PopupFactory MakeGlassPopover(
    PopoverBody content,
    DismissalState dismissal = {},
    std::shared_ptr<const Rect> anchor = {},
    bool vertical = true
) {
  if (!content.build) throw std::invalid_argument("HuxerUI LiquidGlass popover requires a content factory");
  return [content = std::move(content),
          dismissal = std::move(dismissal),
          anchor = std::move(anchor), vertical](PopupContext popup) {
    return GlassPopoverContent(std::move(popup), content, dismissal, anchor, vertical);
  };
}

LayerId ShowPopover(
    const PopupHandle& popup,
    const ViewHandle& target,
    PopoverBody content,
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

constexpr float choice_height = 38.0F;
constexpr float choice_spacing = 2.0F;

View SelectGlyph(Color color, bool checked) {
  return Canvas([color, checked](PaintContext& paint, Size) {
    Path path;
    if (checked) path.MoveTo({3.0F, 8.0F}).LineTo({6.5F, 11.5F}).LineTo({13.0F, 4.5F});
    else path.MoveTo({3.0F, 6.0F}).LineTo({8.0F, 11.0F}).LineTo({13.0F, 6.0F});
    paint.StrokePath(path, color, StrokeStyle{.width = 1.5F, .cap = StrokeCap::Round, .join = StrokeJoin::Round});
  }).With(Frame{.width = 16.0F, .height = 16.0F}, Semantics{.hidden = true});
}

bool FocusChoice(const ViewHandle& target, const ScrollController& scroll, std::size_t index, bool show_ring) {
  const auto metrics = scroll.Metrics();
  const float top = static_cast<float>(index) * (choice_height + choice_spacing);
  if (top < metrics.offset) scroll.ScrollTo(top);
  else if (top + choice_height > metrics.offset + metrics.viewport_extent) {
    scroll.ScrollTo(top + choice_height - metrics.viewport_extent);
  }
  return target.RequestFocus(show_ring);
}

struct InitialChoiceFocus {
  ViewHandle target;
  ScrollController scroll;
  std::size_t index;

  class Extension;
  bool operator==(const InitialChoiceFocus&) const = default;
};

class InitialChoiceFocus::Extension final : public NodeExtension {
public:
  Extension(ViewNode&, const InitialChoiceFocus& focus) : focus_(focus) {}
  void Update(ViewNode&, const InitialChoiceFocus& focus) { focus_ = focus; }

  FrameResult OnFrame(ViewNode&, const FrameInfo&) override {
    if (pending_ && focus_.scroll.IsConnected()) {
      pending_ = !FocusChoice(focus_.target, focus_.scroll, focus_.index, false);
    }
    return {.needs_frame = pending_};
  }

private:
  InitialChoiceFocus focus_;
  bool pending_ = true;
};

[[huxerui::composable]]
View SelectChoices(const std::vector<StringVariant>& options, std::size_t selected, float width,
                   const std::function<void(std::size_t)>& choose) {
  const auto& style = UseEnvironment<GlassStyle>();
  const auto scroll = UseScrollController();
  auto targets = std::make_shared<std::vector<ViewHandle>>();
  targets->reserve(options.size());
  for (std::size_t index = 0; index < options.size(); ++index) targets->push_back(UseViewHandle());

  auto fill = style.selected_fill;
  if (style.backdrop != GlassBackdropMode::Solid) fill.alpha *= 0.72F;
  std::vector<View> rows;
  rows.reserve(options.size());
  for (std::size_t index = 0; index < options.size(); ++index) {
    const bool active = index == selected;
    rows.emplace_back(Row {
      Text(options[index]).LineLimit(1).With(Grow(), Foreground(style.foreground)),
      SelectGlyph(active ? style.focus : Color::Transparent(), true),
    }.OnClick([choose, index] { choose(index); })
        .On<ViewEvents::KeyDown>([targets, scroll, index](const KeyEvent& key) {
          const auto last = targets->size() - 1;
          std::size_t next;
          switch (key.key) {
          case Key::ArrowUp: next = index == 0 ? 0 : index - 1; break;
          case Key::ArrowDown: next = std::min(index + 1, last); break;
          case Key::Home: next = 0; break;
          case Key::End: next = last; break;
          default: return false;
          }
          return FocusChoice((*targets)[next], scroll, next, true);
        })
        .With((*targets)[index], Focusable{}, Frame{.height = choice_height}, Padding(EdgeInsets::Symmetric(11.0F, 0.0F)),
              Spacing(8.0F), CrossAlign(CrossAxisAlignment::Center), CornerRadius(15.0F),
              Background(active ? fill : Color::Transparent()),
              Indication{
                  .focus = IndicationLayer{.border = Border{.color = style.focus, .width = 1.5F}},
                  .hover = IndicationLayer{.fill = style.hover},
              },
              Semantics{.role = SemanticRole::ListItem, .label = options[index], .selected = active,
                        .descendants = SemanticDescendantPolicy::Exclude}));
  }
  return ScrollView(Column(std::move(rows)).With(
      Spacing(choice_spacing), CrossAlign(CrossAxisAlignment::Stretch)
  )).ScrollAxis(Axis::Vertical).Controller(scroll).With(
      Frame{.width = width, .max_height = 246.0F}, Padding(6.0F),
      InitialChoiceFocus{(*targets)[selected], scroll, selected},
      Semantics{.role = SemanticRole::List, .collection = SemanticCollection{.item_count = options.size()}}
  );
}

struct SelectSession : std::enable_shared_from_this<SelectSession> {
  SelectSession(PopupHandle popup, ViewHandle target, std::shared_ptr<const Rect> anchor, State<bool> expanded)
      : popup(std::move(popup)), target(std::move(target)), anchor(std::move(anchor)), expanded(std::move(expanded)) {}

  PopupFactory Factory() {
    return MakeGlassPopover({
        .build = [weak = weak_from_this(), choices = options, index = selected,
                  panel_width = std::max(width, 148.0F)](GlassPopoverContext) {
          return SelectChoices(choices, index, panel_width, [weak](std::size_t choice) {
            if (const auto session = weak.lock()) session->Close(choice);
          });
        },
        .text_only = true,
    }, dismissal, anchor);
  }

  void Open() {
    if (layer || !enabled) return;
    dismissal = std::make_shared<State<PopoverDismissal>>(PopoverDismissal{});
    layer = popup.Show(target, Factory(), {
        .placement = {.alignment = AnchorAlignment::End},
        .gap = 5.0F,
        .trap_focus = true,
        .on_dismiss_request = [weak = weak_from_this()] {
          if (const auto session = weak.lock()) session->Close();
        },
    });
    expanded = true;
  }

  void Close(std::optional<std::size_t> choice = {}) {
    if (!layer) return;
    RequestPopoverDismissal(*dismissal, [weak = weak_from_this(), choice] {
      if (const auto session = weak.lock()) {
        session->Reset();
        if (choice && *choice < session->options.size() && *choice != session->selected) session->on_changed(*choice);
      }
    });
  }

  void Reset() {
    layer.reset();
    dismissal.reset();
    expanded = false;
  }

  PopupHandle popup;
  ViewHandle target;
  std::shared_ptr<const Rect> anchor;
  State<bool> expanded;
  std::optional<LayerId> layer;
  DismissalState dismissal;
  std::vector<StringVariant> options;
  std::function<void(std::size_t)> on_changed;
  GlassStyle style;
  std::size_t selected = 0;
  float width = 0.0F;
  bool enabled = true;
  bool dirty = false;
};

struct SelectTrigger {
  std::shared_ptr<SelectSession> session;
  PopupHandle popup;
  TaskScope tasks;
  std::vector<StringVariant> options;
  std::function<void(std::size_t)> on_changed;
  std::size_t selected;
  GlassStyle style;

  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode& node, const SelectTrigger& trigger) : session_(trigger.session), tasks_(trigger.tasks) {
      Update(node, trigger);
    }

    ~Extension() override {
      if (session_->layer) session_->popup.Dismiss(*session_->layer);
    }

    void Update(ViewNode& node, const SelectTrigger& trigger) {
      session_->enabled = node.IsEnabled();
      session_->popup = trigger.popup;
      session_->dirty |= session_->options != trigger.options || session_->selected != trigger.selected ||
                         session_->style != trigger.style;
      session_->options = trigger.options;
      session_->selected = trigger.selected;
      session_->on_changed = trigger.on_changed;
      session_->style = trigger.style;
    }

    FrameResult OnFrame(ViewNode& node, const FrameInfo&) override {
      session_->enabled = node.IsEnabled();
      const float width = node.Bounds().width;
      if ((std::exchange(session_->dirty, false) || session_->width != width || !session_->enabled) && session_->layer) {
        tasks_.Post([weak = std::weak_ptr(session_), layer = *session_->layer] {
          const auto session = weak.lock();
          if (!session || session->layer != layer) return;
          if (!session->enabled) {
            session->popup.Dismiss(layer);
            session->Reset();
          } else {
            const auto& request = *session->dismissal;
            if (!request->requested && !session->popup.Update(layer, session->Factory())) session->Reset();
          }
        });
      }
      session_->width = width;
      return {};
    }

    void BuildSemantics(SemanticBuilder& builder) const override {
      builder.SetOwner(Semantics{.role = SemanticRole::ComboBox, .read_only = true});
      builder.AddAction(0, session_->layer ? SemanticActionKind::Collapse : SemanticActionKind::Expand);
    }

    bool OnSemanticAction(std::uint64_t local_id, const SemanticAction& action) override {
      if (local_id != 0 || !session_->enabled) return false;
      if (action.kind == SemanticActionKind::Expand) session_->Open();
      else if (action.kind == SemanticActionKind::Collapse && session_->layer) session_->Close();
      else return false;
      return true;
    }

  private:
    std::shared_ptr<SelectSession> session_;
    TaskScope tasks_;
  };

  bool operator==(const SelectTrigger&) const { return false; }
};

} // namespace

GlassPopoverContext::GlassPopoverContext(LayerId id, std::function<void(std::function<void()>)> dismiss)
    : id_(id), dismiss_(std::move(dismiss)) {}

void GlassPopoverContext::Dismiss(std::function<void()> on_dismissed) const {
  if (dismiss_) dismiss_(std::move(on_dismissed));
}

PopupFactory GlassPopover(GlassPopoverFactory content) {
  return MakeGlassPopover({std::move(content)});
}

PopupFactory GlassMenu(std::vector<GlassMenuItem> items) {
  return MakeGlassPopover(MakeGlassMenuContent(std::move(items)));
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
  return ShowPopover(popup, anchor, {std::move(content)}, std::move(options), {});
}

LayerId ShowGlassPopover(
    const PopupHandle& popup, const GlassPopoverAnchor& anchor, GlassPopoverFactory content, PopupOptions options
) {
  return ShowPopover(popup, anchor.target_, {std::move(content)}, std::move(options), anchor.bounds_);
}

LayerId ShowGlassMenu(
    const PopupHandle& popup, const ViewHandle& anchor, std::vector<GlassMenuItem> items, PopupOptions options
) {
  return ShowPopover(popup, anchor, MakeGlassMenuContent(std::move(items)), std::move(options), {});
}

LayerId ShowGlassMenu(
    const PopupHandle& popup, const GlassPopoverAnchor& anchor, std::vector<GlassMenuItem> items, PopupOptions options
) {
  return ShowPopover(popup, anchor.target_, MakeGlassMenuContent(std::move(items)), std::move(options), anchor.bounds_);
}

[[huxerui::composable]]
View GlassSelect(StringVariant label, std::vector<StringVariant> options, std::size_t selected,
                 std::function<void(std::size_t)> on_changed) {
  if (selected >= options.size() || !on_changed) {
    throw std::invalid_argument("HuxerUI LiquidGlass select requires options, a valid selection, and a change handler");
  }
  const auto& style = UseEnvironment<GlassStyle>();
  const auto popup = UsePopup();
  const auto anchor = UseGlassPopoverAnchor();
  const auto expanded = UseState(false);
  const std::shared_ptr<SelectSession> session =
      UseState(std::make_shared<SelectSession>(popup, anchor.target_, anchor.bounds_, expanded));
  const bool is_expanded = expanded;
  const auto value = options[selected];
  return Row {
    Text(value).LineLimit(1).With(Grow(), Foreground(style.foreground)),
    SelectGlyph(style.foreground, false),
  }.OnClick([session] { session->Open(); }).On<ViewEvents::KeyDown>([session](const KeyEvent& key) {
    if (key.modifiers.alt || key.modifiers.control || key.modifiers.meta ||
        (key.key != Key::ArrowUp && key.key != Key::ArrowDown)) return false;
    if (!key.repeat) session->Open();
    return true;
  }).With(
      anchor, Focusable{}, Frame{.height = 44.0F, .min_width = 96.0F},
      Padding(EdgeInsets::Symmetric(13.0F, 0.0F)), Spacing(6.0F), CrossAlign(CrossAxisAlignment::Center),
      CornerRadius(22.0F), GlassSurface{.use_theme_tint = true}, GlassPress{},
      SelectTrigger{session, popup, UseTaskScope(), std::move(options), std::move(on_changed), selected, style},
      Semantics{.label = std::move(label), .value = value, .expanded = is_expanded,
                .descendants = SemanticDescendantPolicy::Exclude}
  );
}

} // namespace huxerui::liquidglass
