#include <huxerui/liquidglass.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

#include <huxerui/bitmap.h>
#include <huxerui/indication.h>
#include <huxerui/layout.h>
#include <huxerui/semantics.h>
#include <huxerui/state.h>
#include <huxerui/task.h>

namespace huxerui::liquidglass {
namespace {

constexpr float control_height = 44.0F;
constexpr Size switch_track_size{61.0F, 27.0F};

void PaintThumb(PaintContext& paint, Rect lens, float progress, float held, float stretch, float opacity) {
  const float width = lens.width;
  const float height = lens.height;
  const CornerRadii radii{std::min(width, height) * 0.5F};
  paint.DrawShadow(lens, Color::Rgb(2, 10, 23, 0.36F * opacity), {}, 4.0F, 0.0F, radii);
  if (opacity == 1.0F) {
    paint.DrawBackdrop(lens, MakeFilter({
        .blur_sigma = 0.0F,
        .refraction = 10.0F + 4.0F * held + 0.42F * stretch,
        .edge_width = 8.0F,
        .dispersion = 0.46F,
        .highlight = 0.68F,
    }), radii);
  }
  paint.DrawRect(lens, Color::Rgb(210, 247, 255, (0.17F + 0.08F * progress + 0.05F * held) * opacity), radii);
  paint.DrawBorder(lens, Color::Rgb(222, 249, 255, 0.52F * opacity), StrokeStyle{.width = 0.85F}, radii);
  Path glint;
  glint.MoveTo({lens.x + width * 0.21F, lens.y + height * 0.23F})
      .CubicTo({lens.x + width * 0.33F, lens.y + height * 0.10F},
               {lens.x + width * 0.46F, lens.y + height * 0.08F},
               {lens.x + width * 0.59F, lens.y + height * 0.12F});
  paint.StrokePath(std::move(glint), Color::Rgb(244, 255, 255, (0.68F + 0.18F * held) * opacity),
                   StrokeStyle{.width = 0.95F, .cap = StrokeCap::Round});
}

struct SwitchGlass {
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode&, const SwitchGlass& glass) : position_(glass.checked ? 1.0F : 0.0F) {}

    void Update(ViewNode&, const SwitchGlass& glass) {
      const float target = glass.checked ? 1.0F : 0.0F;
      if (position_.Target() != target) {
        position_.AnimateTo(target, SpringSpec{.stiffness = 420.0F, .damping_ratio = 0.62F});
      }
    }

    void OnInteraction(ViewNode&, const InteractionState& state, const std::optional<InteractionEvent>&) override {
      const float target = state.enabled && state.pressed ? 1.0F : 0.0F;
      if (press_.Target() != target) {
        press_.AnimateTo(target, SpringSpec{.stiffness = 570.0F, .damping_ratio = 0.79F});
      }
    }

    FrameResult OnFrame(ViewNode&, const FrameInfo& frame) override {
      const auto position = position_.Advance(frame);
      const auto press = press_.Advance(frame);
      if (position.changed || press.changed || reduced_motion_ != frame.reduced_motion) {
        InvalidatePaint(PaintInvalidation::Foreground);
      }
      reduced_motion_ = frame.reduced_motion;
      return {.needs_frame = position.needs_frame || press.needs_frame};
    }

    void PaintAboveContent(const ViewNode& node, PaintContext& paint) const override {
      const auto content = node.ContentBounds();
      const float track_width = std::min(content.width, switch_track_size.width);
      const float track_height = std::min(content.height, switch_track_size.height);
      if (track_width < 20.0F || track_height < 12.0F) return;

      const float progress = std::clamp(position_.Value(), 0.0F, 1.0F);
      const float held = reduced_motion_ ? 0.0F : std::clamp(press_.Value(), 0.0F, 1.0F);
      const float center_y = content.y + content.height * 0.5F;
      const Rect track{content.x, center_y - track_height * 0.5F, track_width, track_height};
      const float opacity = node.IsEnabled() ? 1.0F : 0.48F;
      PaintTrack(paint, track, progress, opacity);

      const float rest_width = std::min(track_height + 5.0F, track_width * 0.64F);
      const float travel = track_width - rest_width;
      const float spring_position = std::clamp(position_.Value(), -0.07F, 1.07F);
      const float center_x = track.x + rest_width * 0.5F + travel * spring_position;
      const float stretch = reduced_motion_ ? 0.0F : std::min(std::abs(position_.Velocity()) * 0.76F, 6.0F);
      const float width = rest_width + 7.0F * held + 1.5F * stretch;
      const float height = track_height + 2.0F + 5.0F * held - 0.44F * stretch;
      const Rect lens{center_x - width * 0.5F, center_y - height * 0.5F - 1.5F * held, width, height};
      PaintThumb(paint, lens, progress, held, stretch, opacity);
    }

  private:
    static void PaintTrack(PaintContext& paint, Rect track, float progress, float opacity) {
      const CornerRadii radii{track.height * 0.5F};
      constexpr Color off = Color::Rgb(65, 92, 124, 0.52F);
      constexpr Color on = Color::Rgb(23, 171, 136, 0.90F);
      paint.DrawRect(track, Color{
          std::lerp(off.red, on.red, progress),
          std::lerp(off.green, on.green, progress),
          std::lerp(off.blue, on.blue, progress),
          std::lerp(off.alpha, on.alpha, progress) * opacity,
      }, radii);
      paint.DrawBorder(track, Color::Rgb(174, 226, 246, (0.39F + 0.12F * progress) * opacity), StrokeStyle{.width = 0.85F}, radii);

      const float center_y = track.y + track.height * 0.5F;
      const float marker_inset = track.height * 0.52F;
      const float on_x = track.x + marker_inset;
      const float off_x = track.x + track.width - marker_inset;
      constexpr StrokeStyle mark_stroke{.width = 1.15F, .cap = StrokeCap::Round};
      if (progress > 0.0F) {
        paint.DrawLine({on_x, center_y - 3.0F}, {on_x, center_y + 3.0F}, Color::Rgb(214, 255, 243, 0.84F * progress * opacity),
                       mark_stroke);
      }
      if (progress < 1.0F) {
        paint.DrawBorder({off_x - 3.0F, center_y - 3.0F, 6.0F, 6.0F},
                         Color::Rgb(205, 228, 247, 0.72F * (1.0F - progress) * opacity), mark_stroke, 3.0F);
      }
    }

    MotionController position_;
    MotionController press_;
    bool reduced_motion_ = false;
  };

  bool checked;
  bool operator==(const SwitchGlass&) const = default;
};

Rect SliderTrack(const ViewNode& node) {
  const auto bounds = node.ContentBounds();
  const float inset = std::min(18.0F, bounds.width * 0.25F);
  const float height = std::min(8.0F, bounds.height);
  return {bounds.x + inset, bounds.y + (bounds.height - height) * 0.5F, bounds.width - 2.0F * inset, height};
}

struct SliderGlass {
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode& node, const SliderGlass& slider)
        : value_(slider.value), range_(slider.range), enabled_(node.IsEnabled()) {}

    void Update(ViewNode&, const SliderGlass& slider) {
      cancel_pending_ |= pointer_.has_value() && range_ != slider.range;
      value_ = slider.value;
      range_ = slider.range;
      InvalidatePaint(PaintInvalidation::Foreground);
    }

    void OnInteraction(ViewNode&, const InteractionState& state, const std::optional<InteractionEvent>&) override {
      if (enabled_ == state.enabled) return;
      enabled_ = state.enabled;
      InvalidatePaint(PaintInvalidation::Foreground);
    }

    FrameResult OnFrame(ViewNode& node, const FrameInfo& frame) override {
      if (cancel_pending_ || (pointer_ && !node.IsEnabled())) Cancel();
      const auto lift = lift_.Advance(frame);
      if (lift.changed || reduced_motion_ != frame.reduced_motion) InvalidatePaint(PaintInvalidation::Foreground);
      reduced_motion_ = frame.reduced_motion;
      return {.needs_frame = lift.needs_frame};
    }

    bool HitTest(ViewNode& node, Point point) const override {
      return node.IsEnabled() && node.Bounds().Contains(point) && !SliderTrack(node).IsEmpty();
    }

    PointerResult OnPointer(ViewNode& node, const PointerEvent& event) override {
      if (!node.IsEnabled() || cancel_pending_) {
        Cancel();
        return PointerResult::Ignored;
      }
      if (event.type == PointerEventType::Down) {
        if (pointer_ || event.changed_button != PointerButton::Primary || !HitTest(node, event.position)) {
          return PointerResult::Ignored;
        }
        const auto track = SliderTrack(node);
        const float delta = event.position.x - (track.x + track.width * Progress());
        grab_offset_ = std::abs(delta) <= 12.0F ? delta : 0.0F;
        pointer_ = event.pointer_id;
        proposal_ = value_;
        AnimateLift(1.0F);
        EmitEvent<SliderEvents::Started>(value_);
        if (std::abs(delta) > 12.0F) ProposeAt(track, event.position.x);
        return PointerResult::Capture;
      }
      if (pointer_ != event.pointer_id) return PointerResult::Ignored;
      if (event.type == PointerEventType::Cancel) {
        Cancel();
        return PointerResult::Handled;
      }
      if (event.type != PointerEventType::Move && event.type != PointerEventType::Up) return PointerResult::Ignored;
      ProposeAt(SliderTrack(node), event.position.x);
      if (event.type == PointerEventType::Up) {
        const float final = proposal_;
        pointer_.reset();
        AnimateLift(0.0F);
        EmitEvent<SliderEvents::Committed>(final);
      }
      return PointerResult::Handled;
    }

    bool OnKey(ViewNode& node, const KeyEvent& event) override {
      if (!node.IsEnabled() || event.type != KeyEventType::Down) return false;
      if (event.key == Key::Escape && pointer_) {
        Cancel();
        return true;
      }
      if (pointer_ || event.modifiers.alt || event.modifiers.control || event.modifiers.meta) return false;
      switch (event.key) {
      case Key::ArrowLeft:
      case Key::ArrowDown: return Adjust(value_ - Increment());
      case Key::ArrowRight:
      case Key::ArrowUp: return Adjust(value_ + Increment());
      case Key::Home: return Adjust(range_.minimum);
      case Key::End: return Adjust(range_.maximum);
      default: return false;
      }
    }

    void BuildSemantics(SemanticBuilder& builder) const override {
      builder.SetOwner(Semantics{
          .role = SemanticRole::Slider,
          .range = SemanticRange{range_.minimum, range_.maximum, value_, range_.step},
      });
      builder.AddAction(0, SemanticActionKind::SetValue);
      builder.AddAction(0, SemanticActionKind::Increment);
      builder.AddAction(0, SemanticActionKind::Decrement);
    }

    bool OnSemanticAction(std::uint64_t local_id, const SemanticAction& action) override {
      if (local_id != 0 || !enabled_ || pointer_) return false;
      if (action.kind == SemanticActionKind::SetValue) {
        const auto* requested = std::get_if<double>(&action.value);
        return requested && std::isfinite(*requested) && Adjust(*requested);
      }
      if (action.kind == SemanticActionKind::Increment) return Adjust(value_ + Increment());
      if (action.kind == SemanticActionKind::Decrement) return Adjust(value_ - Increment());
      return false;
    }

    void PaintAboveContent(const ViewNode& node, PaintContext& paint) const override {
      const auto track = SliderTrack(node);
      if (track.IsEmpty()) return;
      const float progress = Progress();
      const float active_width = track.width * progress;
      const float center_x = track.x + active_width;
      const float center_y = track.y + track.height * 0.5F;
      const float opacity = node.IsEnabled() ? 1.0F : 0.48F;
      const auto radii = CornerRadii{track.height * 0.5F};
      paint.DrawRect(track, Color::Rgb(85, 118, 158, 0.42F * opacity), radii);
      if (active_width > 0.0F) {
        paint.DrawRect({track.x, track.y, active_width, track.height}, Color::Rgb(60, 224, 177, 0.84F * opacity), radii);
      }
      paint.DrawBorder(track, Color::Rgb(197, 241, 255, 0.28F * opacity), StrokeStyle{.width = 0.8F}, radii);
      for (const float position : {0.25F, 0.5F, 0.75F}) {
        paint.DrawCircle({track.x + track.width * position, center_y}, 1.05F, Color::Rgb(231, 250, 255, 0.68F * opacity));
      }

      // The active thumb enlarges over the rail while the accepted value continues to follow the pointer.
      const float held = reduced_motion_ ? 0.0F : std::clamp(lift_.Value(), 0.0F, 1.0F);
      const float width = 19.0F + 15.0F * held;
      const float height = 19.0F + 10.0F * held;
      const Rect thumb{center_x - width * 0.5F, center_y - height * 0.5F - held, width, height};
      PaintThumb(paint, thumb, progress, held, 0.0F, opacity);
    }

  private:
    double Extent() const { return static_cast<double>(range_.maximum) - range_.minimum; }

    float Progress() const {
      return static_cast<float>((static_cast<double>(value_) - range_.minimum) / Extent());
    }

    double Increment() const { return range_.step ? *range_.step : Extent() / 100.0; }

    float Constrain(double requested) const {
      if (requested <= range_.minimum) return range_.minimum;
      if (requested >= range_.maximum) return range_.maximum;
      if (range_.step) {
        requested = range_.minimum + std::round((requested - range_.minimum) / *range_.step) * *range_.step;
      }
      return static_cast<float>(std::clamp(requested, double(range_.minimum), double(range_.maximum)));
    }

    bool Adjust(double requested) {
      const float next = Constrain(requested);
      if (next == value_) return true;
      EmitEvent<SliderEvents::Started>(value_);
      EmitEvent<SliderEvents::Changed>(next);
      EmitEvent<SliderEvents::Committed>(next);
      return true;
    }

    void ProposeAt(Rect track, float x) {
      if (track.IsEmpty()) return;
      const double fraction = std::clamp((x - grab_offset_ - track.x) / track.width, 0.0F, 1.0F);
      const float next = Constrain(range_.minimum + fraction * Extent());
      if (next == proposal_) return;
      proposal_ = next;
      EmitEvent<SliderEvents::Changed>(next);
    }

    void Cancel() {
      cancel_pending_ = false;
      if (!pointer_) return;
      pointer_.reset();
      AnimateLift(0.0F);
      EmitEvent<SliderEvents::Canceled>();
    }

    void AnimateLift(float target) {
      lift_.AnimateTo(target, SpringSpec{.stiffness = 520.0F, .damping_ratio = 0.70F});
    }

    float value_;
    GlassSliderRange range_;
    std::optional<std::int64_t> pointer_;
    float proposal_ = 0.0F;
    float grab_offset_ = 0.0F;
    MotionController lift_;
    bool enabled_;
    bool reduced_motion_ = false;
    bool cancel_pending_ = false;
  };

  float value;
  GlassSliderRange range;
  bool operator==(const SliderGlass&) const = default;
};

constexpr float droplet_margin = 1.0F;
constexpr float droplet_refraction = 20.0F;
constexpr float droplet_dispersion = 0.85F;

const Bitmap& PressLight() {
  static const Bitmap bitmap = [] {
    constexpr int extent = 64;
    Bytes pixels;
    pixels.reserve(extent * extent * 4);
    for (int y = 0; y < extent; ++y) {
      for (int x = 0; x < extent; ++x) {
        const float dx = (static_cast<float>(x) + 0.5F) * 2.0F / extent - 1.0F;
        const float dy = (static_cast<float>(y) + 0.5F) * 2.0F / extent - 1.0F;
        const float falloff = std::max(1.0F - std::hypot(dx, dy), 0.0F);
        pixels.insert(pixels.end(), {
            std::byte{235}, std::byte{248}, std::byte{255},
            static_cast<std::byte>(std::lround(206.0F * falloff * (0.32F + 0.68F * falloff))),
        });
      }
    }
    return Bitmap::FromRgba8(extent, extent, std::move(pixels));
  }();
  return bitmap;
}

BackdropFilter TabGlass(float taper, float lift) {
  static const auto shader = [] {
    constexpr auto body = R"(
TAB_VEC4 huxerui_backdrop(HuxerUIBackdropInput data) {
  float taper = huxerui_parameter(data, 0);
  float margin = huxerui_parameter(data, 1);
  float refraction = huxerui_parameter(data, 2);
  float lift = huxerui_parameter(data, 3);
  float radius = min(data.size.x, data.size.y) * 0.5 - margin;
  float left_radius = radius * (1.0 - 0.45 * max(taper, 0.0));
  float right_radius = radius * (1.0 - 0.45 * max(-taper, 0.0));
  float span = max(data.size.x - 2.0 * margin - left_radius - right_radius, 0.001);
  TAB_VEC2 p = data.position - TAB_VEC2(margin + left_radius, data.size.y * 0.5);
  float slope = (right_radius - left_radius) / span;
  // Project onto the axis of the capsule with linearly varying radius.
  float axis = clamp(p.x + slope * abs(p.y) / sqrt(max(1.0 - slope * slope, 0.001)), 0.0, span);
  TAB_VEC2 delta = p - TAB_VEC2(axis, 0.0);
  float distance_to_axis = length(delta);
  float edge = distance_to_axis - (left_radius + slope * axis);
  TAB_VEC4 sharp = huxerui_sample_backdrop(data, data.position);
  if (edge >= 0.7) return sharp;

  float coverage = 1.0 - smoothstep(-0.7, 0.7, edge);
  float depth = max(-edge, 0.0);
  float rim = 1.0 - smoothstep(0.0, 12.0 + 6.0 * lift, depth);
  float band = smoothstep(0.25, 2.5, depth) * (1.0 - smoothstep(4.0, 7.0 + 11.0 * lift, depth));
  TAB_VEC2 inward = -delta / max(distance_to_axis, 0.001);
  float leading = max(-inward.x * taper, 0.0);
  float bend = min(1.0, 0.38 + 0.57 * lift + 0.20 * leading);
  // Restrict the displaced samples to the rim so labels stay crisp through the center.
  TAB_VEC4 glass = sharp;
  if (band > 0.0) {
    TAB_VEC2 refracted = data.position - inward * (band * refraction * bend);
    glass = huxerui_sample_backdrop(data, refracted);
    if (lift > 0.0) {
      TAB_VEC2 fringe = inward * (band * lift * 0.85);
      TAB_VEC4 red = huxerui_sample_backdrop(data, refracted + fringe);
      TAB_VEC4 blue = huxerui_sample_backdrop(data, refracted - fringe);
      if (red.a > 0.0001) glass.r = min(red.r / red.a, 1.0) * glass.a;
      if (blue.a > 0.0001) glass.b = min(blue.b / blue.a, 1.0) * glass.a;
    }
  }
  float light = dot(inward, TAB_VEC2(0.6, 0.8));
  float specular = 1.0 - smoothstep(0.25, 1.65, depth);
  float shine = 0.055 + 0.025 * lift + (0.06 * rim + (0.37 + 0.10 * lift) * specular) *
                  (0.23 + 0.77 * max(light, 0.0));
  glass.rgb *= 1.0 - (0.19 + 0.12 * lift) * rim * max(-light, 0.0);
  glass.rgb += (TAB_VEC3(glass.a, glass.a, glass.a) - glass.rgb) * shine;
  // Backdrop replaces pixels, so the exterior keeps the original sample.
  return sharp + (glass - sharp) * coverage;
}
)";
    using Language = BackdropShader::Language;
    const auto glsl = std::string("\n#define TAB_VEC2 vec2\n#define TAB_VEC3 vec3\n#define TAB_VEC4 vec4\n").append(body);
    const auto hlsl_and_metal =
        std::string("\n#define TAB_VEC2 float2\n#define TAB_VEC3 float3\n#define TAB_VEC4 float4\n").append(body);
    return BackdropShader::FromSources(std::array{
        BackdropShader::Source{Language::GlslEs100, glsl},
        BackdropShader::Source{Language::GlslEs300, glsl},
        BackdropShader::Source{Language::Glsl, glsl},
        BackdropShader::Source{Language::Hlsl, hlsl_and_metal},
        BackdropShader::Source{Language::Metal, hlsl_and_metal},
    }, 4);
  }();
  const std::array parameters{taper, droplet_margin, droplet_refraction, lift};
  return BackdropFilter::FromShader(
      shader, parameters, {.outsets = EdgeInsets::All(droplet_refraction + droplet_dispersion)}
  );
}

struct SelectionRequested : Event<void(std::size_t)> {};
struct PreviewTargetChanged : Event<void(std::optional<std::size_t>)> {};

struct TabIndicator {
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode&, const TabIndicator& indicator)
        : selected_(indicator.selected), count_(indicator.count), left_(static_cast<float>(selected_)),
          right_(static_cast<float>(selected_) + 1.0F) {}

    void Update(ViewNode&, const TabIndicator& indicator) {
      if (count_ != indicator.count) {
        count_ = indicator.count;
        pointer_.reset();
        dragging_ = false;
        lift_.Set(0.0F);
      }
      const bool changed = selected_ != indicator.selected;
      selected_ = indicator.selected;
      if (pointer_) return;
      if (changed) {
        // A click can complete between frames. Lift the lens as its springs head toward the new tab.
        lift_.Set(std::max(lift_.Value(), 0.84F));
        RelaxLift();
      }
      ReturnToSelection();
    }

    bool HitTest(ViewNode& node, Point position) const override {
      const Rect bounds = node.ContentBounds();
      const float slot = bounds.width / static_cast<float>(count_);
      return slot > 0.0F && bounds.Contains(position) && SlotAt(bounds, position.x) == selected_;
    }

    PointerResult OnPointer(ViewNode& node, const PointerEvent& event) override {
      const Rect bounds = node.ContentBounds();
      if (event.type == PointerEventType::Down) {
        if (pointer_ || !HitTest(node, event.position)) return PointerResult::Ignored;
        pointer_ = event.pointer_id;
        down_ = event.position;
        drag_offset_y_ = 0.0F;
        bend_.Set(0.0F);
        lift_.Set(std::max(lift_.Value(), 0.44F));
        grab_offset_ = (left_.Value() + right_.Value()) * 0.5F -
                       (event.position.x - bounds.x) / (bounds.width / static_cast<float>(count_));
        lift_.AnimateTo(1.0F, SpringSpec{.stiffness = 530.0F, .damping_ratio = 0.78F});
        return PointerResult::Observe;
      }
      if (pointer_ != event.pointer_id) return PointerResult::Ignored;
      if (event.type == PointerEventType::Move && bounds.width > 0.0F) {
        const float dx = std::abs(event.position.x - down_.x);
        const float dy = std::abs(event.position.y - down_.y);
        if (!dragging_ && dy > 7.0F && dy > dx) {
          FinishDrag();
          return PointerResult::Ignored;
        }
        if (!dragging_ && (dx < 7.0F || dx <= dy)) return PointerResult::Observe;
        const bool accepted = !dragging_;
        dragging_ = true;
        const float center = DragCenter(bounds, event.position.x);
        const float previous = (left_.Value() + right_.Value()) * 0.5F;
        const float impulse = std::clamp((center - previous) * 6.0F, -1.0F, 1.0F);
        if (impulse != 0.0F) {
          bend_.Set(std::clamp(0.40F * bend_.Value() + 0.82F * impulse, -1.0F, 1.0F));
          bend_.AnimateTo(0.0F, TweenSpec{.duration = 0.19, .easing = Easing::EaseOut});
        }
        drag_offset_y_ = std::clamp((event.position.y - down_.y) * 0.24F, -8.0F, 8.0F);
        left_.Set(center - 0.5F);
        right_.Set(center + 0.5F);
        SetPreview(static_cast<std::size_t>(center));
        InvalidatePaint(PaintInvalidation::Foreground);
        return accepted ? PointerResult::CancelTarget : PointerResult::Handled;
      }

      if (event.type == PointerEventType::Up || event.type == PointerEventType::Cancel) {
        const bool commit = event.type == PointerEventType::Up && dragging_ && bounds.width > 0.0F;
        const auto next = commit ? static_cast<std::size_t>(DragCenter(bounds, event.position.x)) : selected_;
        FinishDrag();
        if (commit && next != selected_) EmitEvent<SelectionRequested>(next);
      }
      return PointerResult::Observe;
    }

    FrameResult OnFrame(ViewNode&, const FrameInfo& frame) override {
      if (!pointer_ && preview_) SetPreview(std::nullopt);
      const auto left = left_.Advance(frame);
      const auto right = right_.Advance(frame);
      const auto lift = lift_.Advance(frame);
      const auto bend = bend_.Advance(frame);
      const bool changed =
          left.changed || right.changed || lift.changed || bend.changed || reduced_motion_ != frame.reduced_motion;
      reduced_motion_ = frame.reduced_motion;
      if (changed) InvalidatePaint(PaintInvalidation::Foreground);
      return {.needs_frame = left.needs_frame || right.needs_frame || lift.needs_frame || bend.needs_frame};
    }

    void PaintAboveContent(const ViewNode& node, PaintContext& paint) const override {
      const auto bounds = node.ContentBounds();
      const float count = static_cast<float>(count_);
      const float slot = bounds.width / count;
      if (slot <= 8.0F || bounds.height <= 8.0F) return;

      const float lift = reduced_motion_ ? 0.0F : std::clamp(lift_.Value(), 0.0F, 1.0F);
      const float half_width = std::clamp((right_.Value() - left_.Value()) * 0.5F, 0.32F, count * 0.5F);
      const float center = std::clamp((left_.Value() + right_.Value()) * 0.5F, half_width, count - half_width);
      const float stretch = std::clamp(2.0F * half_width - 1.0F, 0.0F, 1.0F);
      const float spring_direction = std::clamp((left_.Velocity() + right_.Velocity()) / 12.0F, -1.0F, 1.0F);
      const float direction = reduced_motion_ ? 0.0F : dragging_ ? bend_.Value() : stretch * spring_direction;
      const float expansion = 6.0F * lift;
      const float width_gain = expansion + std::abs(direction) * 3.5F;
      paint.DrawBackdrop(
          {bounds.x + (center - half_width) * slot - width_gain,
           bounds.y - expansion + (drag_offset_y_ - 2.0F) * lift,
           2.0F * half_width * slot + width_gain * 2.0F, bounds.height + expansion * 2.0F},
          TabGlass(direction, lift)
      );
    }

  private:
    float DragCenter(Rect bounds, float x) const {
      const float count = static_cast<float>(count_);
      return std::clamp((x - bounds.x) * count / bounds.width + grab_offset_, 0.5F, count - 0.5F);
    }

    std::size_t SlotAt(Rect bounds, float x) const {
      const float last = static_cast<float>(count_ - 1);
      return static_cast<std::size_t>(std::clamp((x - bounds.x) / bounds.width * static_cast<float>(count_),
                                                 0.0F, last));
    }

    void ReturnToSelection() {
      constexpr SpringSpec leading{.stiffness = 560.0F, .damping_ratio = 0.72F};
      constexpr SpringSpec trailing{.stiffness = 240.0F, .damping_ratio = 0.82F};
      const float destination = static_cast<float>(selected_);
      const bool moves_right = destination > left_.Value();
      if (left_.Target() != destination) left_.AnimateTo(destination, moves_right ? trailing : leading);
      if (right_.Target() != destination + 1.0F) right_.AnimateTo(destination + 1.0F, moves_right ? leading : trailing);
    }

    void RelaxLift() {
      lift_.AnimateTo(0.0F, SpringSpec{.stiffness = 410.0F, .damping_ratio = 0.74F});
    }

    void SetPreview(std::optional<std::size_t> target) {
      if (preview_ == target) return;
      preview_ = target;
      EmitEvent<PreviewTargetChanged>(target);
    }

    void FinishDrag() {
      pointer_.reset();
      dragging_ = false;
      RelaxLift();
      ReturnToSelection();
      SetPreview(std::nullopt);
    }

    std::size_t selected_;
    std::size_t count_;
    MotionController left_;
    MotionController right_;
    MotionController lift_;
    MotionController bend_;
    std::optional<std::int64_t> pointer_;
    std::optional<std::size_t> preview_;
    Point down_;
    float grab_offset_ = 0.0F;
    float drag_offset_y_ = 0.0F;
    bool dragging_ = false;
    bool reduced_motion_ = false;
  };

  std::size_t selected;
  std::size_t count;

  bool operator==(const TabIndicator&) const = default;
};

struct MenuDismissal {
  bool requested = false;
  std::function<void()> action;
};

void RequestMenuDismissal(const State<MenuDismissal>& dismissal, std::function<void()> action = {}) {
  if (!dismissal.Get().requested) dismissal = MenuDismissal{true, std::move(action)};
}

struct MenuVisual {
  Rect panel;
  Point source;
  Point join;
  Point outward;
  float neck = 0.0F;
  float label_scale = 0.01F;

  bool operator==(const MenuVisual&) const = default;
};

float SmoothProgress(float start, float end, float value) {
  const float t = std::clamp((value - start) / (end - start), 0.0F, 1.0F);
  return t * t * (3.0F - 2.0F * t);
}

BackdropFilter MenuGlass(const MenuVisual& visual, Rect capture) {
  static const auto shader = [] {
    constexpr auto body = R"(
float menu_edge(MENU_VEC2 p, MENU_VEC2 center, MENU_VEC2 half_size,
                MENU_VEC2 source, MENU_VEC2 join, MENU_VEC2 outward, float neck) {
  float radius = min(20.0, min(half_size.x, half_size.y));
  MENU_VEC2 corner = abs(p - center) - half_size + MENU_VEC2(radius, radius);
  float panel = length(max(corner, MENU_VEC2(0.0, 0.0))) + min(max(corner.x, corner.y), 0.0) - radius;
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
  float edge = menu_edge(p, center, half_size, source, join, outward, neck);
  MENU_VEC4 sharp = huxerui_sample_backdrop(data, p);
  if (edge >= 0.65) return sharp;
  float depth = max(-edge, 0.0);
  float rim = 1.0 - smoothstep(0.0, 8.0, depth);
  MENU_VEC4 glass = sharp;
  float reflection = 0.0;
  if (rim > 0.0) {
    MENU_VEC2 normal = MENU_VEC2(
        menu_edge(p + MENU_VEC2(0.7, 0.0), center, half_size, source, join, outward, neck) - edge,
        menu_edge(p + MENU_VEC2(0.0, 0.7), center, half_size, source, join, outward, neck) - edge);
    normal /= max(length(normal), 0.01);
    glass = huxerui_sample_backdrop(data, p + normal * (8.0 * rim * rim));
    reflection = rim * rim * (0.10 + 0.26 * max(dot(normal, MENU_VEC2(-0.55, -0.83)), 0.0));
  }
  glass.rgb += (MENU_VEC3(0.05, 0.10, 0.18) * glass.a - glass.rgb) * 0.39;
  glass.rgb += (MENU_VEC3(0.86, 0.96, 1.0) * glass.a - glass.rgb) * reflection;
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
    }, 11);
  }();
  const auto& panel = visual.panel;
  const std::array parameters{
      panel.x + panel.width * 0.5F - capture.x, panel.y + panel.height * 0.5F - capture.y,
      panel.width * 0.5F, panel.height * 0.5F,
      visual.source.x - capture.x, visual.source.y - capture.y, visual.join.x - capture.x, visual.join.y - capture.y,
      visual.neck, visual.outward.x, visual.outward.y,
  };
  return BackdropFilter::FromShader(shader, parameters, {.outsets = EdgeInsets::All(8.0F)});
}

struct MenuItemsMotion {
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode&, const MenuItemsMotion& motion) : visual_(motion.visual) {}
    void Update(ViewNode&, const MenuItemsMotion& motion) { visual_ = motion.visual; }

    FrameResult OnFrame(ViewNode& node, const FrameInfo&) override {
      const auto bounds = node.Bounds();
      const auto panel = visual_->panel;
      const auto scale = visual_->label_scale;
      return {.presentation_transform = {
          .m11 = scale,
          .m22 = scale,
          .translate_x = panel.x + (panel.width - bounds.width * scale) * 0.5F,
          .translate_y = panel.y + (panel.height - bounds.height * scale) * 0.5F,
      }};
    }

  private:
    std::shared_ptr<MenuVisual> visual_;
  };

  std::shared_ptr<MenuVisual> visual;
  bool operator==(const MenuItemsMotion&) const = default;
};

struct MenuMotion {
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode& node, const MenuMotion& motion)
        : tasks_(motion.tasks), anchor_(motion.anchor), visual_(motion.visual), vertical_(motion.vertical) {
      if (visual_) {
        scale_.Set(0.0F);
        scale_.AnimateTo(1.0F, TweenSpec{.duration = 0.52, .easing = Easing::Linear});
      } else {
        scale_.AnimateTo(1.0F, SpringSpec{.stiffness = 490.0F, .damping_ratio = 0.48F});
      }
      Update(node, motion);
    }

    void Update(ViewNode&, const MenuMotion& motion) {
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
      if (!visual_ || !anchor_ || anchor_->IsEmpty()) return PaintInvalidation::None;
      const Rect bounds = *anchor_;
      const Point center{bounds.x + bounds.width * 0.5F, bounds.y + bounds.height * 0.5F};
      const auto local = node.WindowToLocal(center);
      if (!local) return PaintInvalidation::None;
      const Rect menu = node.Bounds();
      const float sign = (vertical_ ? local->y < menu.height * 0.5F : local->x < menu.width * 0.5F) ? 1.0F : -1.0F;
      outward_ = vertical_ ? Point{0.0F, sign} : Point{sign, 0.0F};
      source_ = {local->x + outward_.x * bounds.width * 0.5F, local->y + outward_.y * bounds.height * 0.5F};
      return UpdateVisual(menu) ? PaintInvalidation::Content : PaintInvalidation::None;
    }

    void PaintBehindContent(const ViewNode&, PaintContext& paint) const override {
      if (!visual_ || visual_->panel.IsEmpty()) return;
      const auto& visual = *visual_;
      const auto panel = visual.panel;
      const auto radii = CornerRadii{std::min(20.0F, 0.5F * std::min(panel.width, panel.height))};
      Rect capture{panel.x - 1.0F, panel.y - 1.0F, panel.width + 2.0F, panel.height + 2.0F};
      if (visual.neck > 0.01F) {
        const float margin = visual.neck * 1.2F + 2.0F;
        const float left = std::min(capture.x, std::min(visual.source.x, visual.join.x) - margin);
        const float top = std::min(capture.y, std::min(visual.source.y, visual.join.y) - margin);
        const float right = std::max(capture.x + capture.width, std::max(visual.source.x, visual.join.x) + margin);
        const float bottom = std::max(capture.y + capture.height, std::max(visual.source.y, visual.join.y) + margin);
        capture = {left, top, right - left, bottom - top};
      }
      paint.DrawShadow(panel, Color::Rgb(1, 7, 19, 0.18F * visual.label_scale), {}, 9.0F, 0.0F, radii);
      paint.DrawBackdrop(capture, MenuGlass(visual, capture));
      paint.DrawRect(panel, Color::Rgb(11, 21, 38, 0.19F), radii);
      if (visual.neck <= 0.01F) {
        paint.DrawBorder(panel, Color::Rgb(226, 248, 255, 0.23F), StrokeStyle{.width = 0.8F}, radii);
      }
    }

  private:
    bool UpdateVisual(Rect bounds) {
      if (bounds.IsEmpty()) return false;
      const float phase = std::clamp(phase_, 0.0F, 1.0F);
      const MenuVisual next = closing_ ? ClosingVisual(bounds, phase) : OpeningVisual(bounds, phase);
      if (*visual_ == next) return false;
      *visual_ = next;
      return true;
    }

    MenuVisual OpeningVisual(Rect bounds, float phase) const {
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
      MenuVisual next{
          .panel = {center.x - size.width * 0.5F, center.y - size.height * 0.5F, size.width, size.height},
          .label_scale = std::max(0.01F, scale * SmoothProgress(0.39F, 0.84F, phase)),
      };
      const float neck = 11.0F * SmoothProgress(0.0F, 0.16F, phase) * (1.0F - SmoothProgress(0.46F, 0.82F, phase));
      if (can_attach) Connect(next, source, center, neck);
      return next;
    }

    MenuVisual ClosingVisual(Rect bounds, float phase) const {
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
      const float label_scale = start.label_scale * (1.0F - SmoothProgress(0.0F, 0.45F, phase));
      const float label_fit = std::min(size.width / bounds.width, size.height / bounds.height);
      MenuVisual next{
          .panel = {center.x - size.width * 0.5F, center.y - size.height * 0.5F, size.width, size.height},
          .label_scale = std::max(0.01F, std::min(label_scale, label_fit)),
      };
      if (can_attach) Connect(next, source, center, neck);
      return next;
    }

    void Connect(MenuVisual& visual, Point source, Point center, float neck) const {
      if (neck <= 0.01F) return;
      const float reach = 0.76F * (vertical_ ? visual.panel.height : visual.panel.width) * 0.5F;
      visual.source = source;
      visual.join = {center.x - outward_.x * reach, center.y - outward_.y * reach};
      visual.outward = outward_;
      visual.neck = neck;
    }

    TaskScope tasks_;
    std::shared_ptr<const Rect> anchor_;
    std::shared_ptr<MenuVisual> visual_;
    MotionController scale_{0.54F};
    std::function<void()> finish_;
    MenuVisual closing_start_;
    std::optional<Point> source_;
    Point outward_;
    float phase_ = 0.0F;
    bool vertical_;
    bool closing_ = false;
  };

  TaskScope tasks;
  std::function<void()> finish;
  std::shared_ptr<const Rect> anchor;
  std::shared_ptr<MenuVisual> visual;
  bool vertical = true;

  bool operator==(const MenuMotion& other) const {
    return anchor == other.anchor && visual == other.visual && vertical == other.vertical &&
           static_cast<bool>(finish) == static_cast<bool>(other.finish);
  }
};

[[huxerui::composable]]
View GlassMenuContent(
    PopupContext popup,
    const std::vector<GlassMenuItem>& items,
    const std::optional<State<MenuDismissal>>& dismissal,
    const std::shared_ptr<const Rect>& anchor,
    bool vertical
) {
  const auto local_dismissal = UseState(MenuDismissal{});
  const auto close = dismissal.value_or(local_dismissal);
  const auto& request = close.Get();
  std::function<void()> finish;
  if (request.requested) {
    finish = [popup, action = request.action] {
      if (popup.Dismiss() && action) action();
    };
  }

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
          Foreground(item.enabled ? Color::Rgb(238, 250, 255) : Color::Rgb(145, 161, 179))
      ),
    }.OnClick([close, action = item.on_click] {
      RequestMenuDismissal(close, action);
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
            .focus = IndicationLayer{.fill = Color::Rgb(169, 235, 255, 0.16F)},
            .hover = IndicationLayer{.fill = Color::Rgb(169, 235, 255, 0.10F)},
            .press = IndicationLayer{.fill = Color::Rgb(169, 235, 255, 0.25F)},
        },
        Semantics{
            .role = SemanticRole::MenuItem,
            .label = item.label,
            .descendants = SemanticDescendantPolicy::Exclude,
        }
    ));
  }
  auto menu = Column(std::move(rows)).With(
      Frame{.min_width = 204.0F},
      Padding(6.0F),
      Spacing(2.0F),
      CrossAlign(CrossAxisAlignment::Stretch),
      Semantics{.role = SemanticRole::Menu}
  );
  const auto tasks = UseTaskScope();
  if (anchor) {
    const auto visual = UseState(std::make_shared<MenuVisual>()).Get();
    return Stack {
      std::move(menu).With(MenuItemsMotion{visual}),
    }.With(MenuMotion{tasks, std::move(finish), anchor, visual, vertical});
  }
  return std::move(menu).With(
      GlassSurface{
          .optics = {.blur_sigma = 5.5F, .refraction = 11.0F, .edge_width = 12.0F, .dispersion = 0.35F,
                     .highlight = 0.51F},
          .tint = Color::Rgb(15, 24, 43, 0.38F),
      },
      CornerRadius(20.0F),
      Shadow{Color::Rgb(1, 7, 19, 0.30F), {}, 12.0F, 0.0F},
      MenuMotion{tasks, std::move(finish), {}, {}}
  );
}

PopupFactory MakeGlassMenu(
    std::vector<GlassMenuItem> items,
    std::optional<State<MenuDismissal>> dismissal = {},
    std::shared_ptr<const Rect> anchor = {},
    bool vertical = true
) {
  if (items.empty() || std::ranges::any_of(items, [](const GlassMenuItem& item) {
        return item.enabled && !item.on_click;
      })) {
    throw std::invalid_argument("HuxerUI LiquidGlass menu requires items and callbacks for enabled items");
  }
  return [items = std::move(items),
          dismissal = std::move(dismissal),
          anchor = std::move(anchor), vertical](PopupContext popup) {
    return GlassMenuContent(std::move(popup), items, dismissal, anchor, vertical);
  };
}

LayerId ShowMenu(
    const PopupHandle& popup,
    const ViewHandle& target,
    std::vector<GlassMenuItem> items,
    PopupOptions options,
    std::shared_ptr<const Rect> anchor
) {
  const State dismissal{MenuDismissal{}};
  if (!options.on_dismiss_request) {
    options.on_dismiss_request = [dismissal] { RequestMenuDismissal(dismissal); };
  }
  const auto side = options.placement.side;
  auto content = MakeGlassMenu(
      std::move(items), dismissal, std::move(anchor), side == AnchorSide::Above || side == AnchorSide::Below
  );
  return popup.Show(target, std::move(content), std::move(options));
}

} // namespace

void GlassSurface::Configure(ModifierContext& context) const {
  context.Apply(
      Backdrop(MakeFilter(optics)),
      Background(tint),
      Border{.color = Color::Rgb(240, 249, 255, 0.18F)}
  );
}

void GlassPress::Configure(ModifierContext& context) const {
  context.Apply(Indication{
      .hover = IndicationLayer{
          .fill = Color::Rgb(240, 250, 255, 0.085F),
          .placement = IndicationPlacement::BehindContent,
      },
  });
}

GlassPress::Extension::Extension(ViewNode&, const GlassPress&) {}

void GlassPress::Extension::Update(ViewNode&, const GlassPress&) {}

void GlassPress::Extension::OnInteraction(
    ViewNode&, const InteractionState& state, const std::optional<InteractionEvent>& event
) {
  if (event && event->type == InteractionEvent::Type::Press) {
    origin_ = event->position;
    // Show a pulse even when the complete tap fits between two frames.
    light_.Set(std::max(light_.Value(), 0.45F));
    InvalidatePaint(PaintInvalidation::Content);
  }
  const bool pressed = state.enabled && state.pressed;
  if (pressed == pressed_) return;
  pressed_ = pressed;
  if (event && event->type == InteractionEvent::Type::Release) {
    scale_.Set(std::max(scale_.Value(), 1.095F));
  }
  scale_.AnimateTo(pressed ? 1.15F : 1.0F, SpringSpec{.stiffness = 510.0F, .damping_ratio = 0.70F});
  light_.AnimateTo(pressed ? 1.0F : 0.0F,
                   TweenSpec{.duration = pressed ? 0.08 : 0.20, .easing = Easing::EaseOut});
}

GlassPress::Extension::FrameResult GlassPress::Extension::OnFrame(ViewNode& node, const FrameInfo& frame) {
  const auto scale = scale_.Advance(frame);
  const auto light = light_.Advance(frame);
  if (light.changed) InvalidatePaint(PaintInvalidation::Content);
  const float value = frame.reduced_motion ? 1.0F : scale_.Value();
  const auto bounds = node.Bounds();
  return {
      .needs_frame = scale.needs_frame || light.needs_frame,
      .presentation_transform = {
          .m11 = value,
          .m22 = value,
          .translate_x = (1.0F - value) * bounds.width * 0.5F,
          .translate_y = (1.0F - value) * bounds.height * 0.5F,
      },
  };
}

void GlassPress::Extension::PaintBehindContent(const ViewNode& node, PaintContext& paint) const {
  const auto bounds = node.Bounds();
  const float alpha = std::clamp(light_.Value(), 0.0F, 1.0F);
  if (bounds.IsEmpty() || alpha == 0.0F) return;
  const Point point = origin_.value_or(Point{bounds.width * 0.5F, bounds.height * 0.5F});
  const float width = bounds.width * 1.72F;
  const float height = bounds.height * 2.68F;
  const auto center_x = std::clamp(point.x, bounds.x, bounds.x + bounds.width);
  const auto center_y = std::clamp(point.y, bounds.y, bounds.y + bounds.height);
  const float radius = std::min(bounds.width, bounds.height) * 0.5F;
  paint.DrawShadow(bounds, Color::Rgb(2, 11, 28, 0.27F * alpha), {}, 8.0F, 0.0F, radius);
  paint.PushClip(bounds, radius);
  paint.DrawImage(PressLight(), {center_x - width * 0.5F, center_y - height * 0.5F, width, height},
                  ImageSampling::Linear, alpha);
  paint.PopClip();
  paint.DrawBorder(bounds, Color::Rgb(205, 239, 255, 0.48F * alpha), StrokeStyle{.width = 1.0F}, radius);
}

View GlassButton(StringVariant label) {
  return Button(std::move(label)).With(
      GlassSurface{}, GlassPress{}, CornerRadius(25.0F), Frame{.height = 48.0F}, Foreground(Color::White())
  );
}

View GlassSwitch(StringVariant label, bool checked, std::function<void(bool)> on_changed) {
  if (!on_changed) throw std::invalid_argument("HuxerUI LiquidGlass switch requires a change handler");
  return Row {
    Stack{}.With(Frame{.width = switch_track_size.width, .height = control_height}),
    Text(label, TextRole::Label).With(InheritForeground{}),
  }.OnClick([checked, on_changed = std::move(on_changed)] { on_changed(!checked); }).With(
      Spacing(8.0F),
      CrossAlign(CrossAxisAlignment::Center),
      Foreground(Color::Rgb(216, 230, 246)),
      Focusable(true),
      Indication{},
      SwitchGlass{checked},
      Semantics{
          .role = SemanticRole::Switch,
          .label = std::move(label),
          .checked = checked ? SemanticCheckedState::Checked : SemanticCheckedState::Unchecked,
          .descendants = SemanticDescendantPolicy::Exclude,
      }
  );
}

View GlassSlider(StringVariant label, float value, std::function<void(float)> on_changed, GlassSliderRange range) {
  if (!std::isfinite(value) || !std::isfinite(range.minimum) || !std::isfinite(range.maximum) ||
      range.minimum >= range.maximum || (range.step && (!std::isfinite(*range.step) || *range.step <= 0.0F)) ||
      !on_changed) {
    throw std::invalid_argument("HuxerUI LiquidGlass slider requires a finite value, increasing range, and handler");
  }
  const float current = std::clamp(value, range.minimum, range.maximum);
  return Stack{}.On<SliderEvents::Changed>(std::move(on_changed)).With(
      Frame{.height = control_height, .min_width = 140.0F},
      Focusable(true),
      SliderGlass{current, range},
      Semantics{.label = std::move(label)}
  );
}

[[huxerui::composable]]
View GlassTabBar(std::vector<GlassTabItem> items, std::size_t selected, std::function<void(std::size_t)> on_changed) {
  const auto count = items.size();
  if (count == 0 || selected >= count || !on_changed) {
    throw std::invalid_argument("HuxerUI LiquidGlass tabs require items, a valid selection, and a change handler");
  }
  auto preview = UseState(std::optional<std::size_t>{});
  const auto target = preview.Get().value_or(selected);
  const auto visible_target = target < count ? target : selected;
  std::vector<View> tabs;
  tabs.reserve(count);
  for (std::size_t index = 0; index < count; ++index) {
    auto& item = items[index];
    const bool active = index == selected;
    std::vector<View> label;
    if (item.icon) label.push_back(View(*item.icon).With(InheritForeground{}));
    label.push_back(Text(item.label, TextRole::Label).LineLimit(1).With(InheritForeground{}));
    tabs.push_back(Column(std::move(label))
        .OnClick([on_changed, index, selected] {
          if (index != selected) on_changed(index);
        })
        .On<ViewEvents::KeyDown>([on_changed, selected, count](const KeyEvent& event) {
          if (event.key != Key::ArrowLeft && event.key != Key::ArrowRight) return false;
          const auto next = event.key == Key::ArrowLeft ? (selected == 0 ? count - 1 : selected - 1)
                                                        : (selected + 1) % count;
          if (next != selected) on_changed(next);
          return true;
        })
        .With(
            Frame{.width = 0.0F},
            Grow(),
            Spacing(3.0F),
            MainAlign(MainAxisAlignment::Center),
            CrossAlign(CrossAxisAlignment::Center),
            CornerRadius(24.0F),
            Foreground(index == visible_target ? Color::Rgb(158, 255, 231) : Color::Rgb(214, 229, 246)),
            Indication{.press = IndicationLayer{.foreground = Color::Rgb(193, 255, 240)}},
            Focusable(true),
            Semantics{
                .role = SemanticRole::Tab,
                .label = item.label,
                .selected = active,
                .descendants = SemanticDescendantPolicy::Exclude,
            }
        ));
  }
  return Row(std::move(tabs))
      .On<SelectionRequested>(std::move(on_changed))
      .On<PreviewTargetChanged>([preview](std::optional<std::size_t> target) { preview = target; })
      .With(
          Frame{.height = 62.0F},
          Padding(5.0F),
          CrossAlign(CrossAxisAlignment::Stretch),
          Background(Color::Rgb(14, 20, 36, 0.25F)),
          Border{.color = Color::Rgb(235, 247, 255, 0.28F)},
          CornerRadius(31.0F),
          TabIndicator{selected, count},
          Semantics{.role = SemanticRole::TabList}
      );
}

PopupFactory GlassMenu(std::vector<GlassMenuItem> items) {
  return MakeGlassMenu(std::move(items));
}

GlassMenuAnchor::GlassMenuAnchor(ViewHandle target, std::shared_ptr<Rect> bounds)
    : target_(std::move(target)), bounds_(std::move(bounds)) {}

void GlassMenuAnchor::Configure(ModifierContext& context) const {
  context.Apply(target_);
}

GlassMenuAnchor::Extension::Extension(ViewNode&, const GlassMenuAnchor& anchor) : bounds_(anchor.bounds_) {}

void GlassMenuAnchor::Extension::Update(ViewNode&, const GlassMenuAnchor& anchor) {
  bounds_ = anchor.bounds_;
}

NodeExtension::PaintInvalidation GlassMenuAnchor::Extension::PrepareGeometry(ViewNode& node, TextMeasurer&) {
  *bounds_ = node.PresentationBounds();
  return PaintInvalidation::None;
}

GlassMenuAnchor UseGlassMenuAnchor() {
  return GlassMenuAnchor(UseViewHandle(), UseState(std::make_shared<Rect>()).Get());
}

LayerId ShowGlassMenu(
    const PopupHandle& popup, const ViewHandle& anchor, std::vector<GlassMenuItem> items, PopupOptions options
) {
  return ShowMenu(popup, anchor, std::move(items), std::move(options), {});
}

LayerId ShowGlassMenu(
    const PopupHandle& popup, const GlassMenuAnchor& anchor, std::vector<GlassMenuItem> items, PopupOptions options
) {
  return ShowMenu(popup, anchor.target_, std::move(items), std::move(options), anchor.bounds_);
}

} // namespace huxerui::liquidglass
