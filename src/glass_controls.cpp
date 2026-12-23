#include <huxerui/liquidglass.h>
#include "glass_optics.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

#include <huxerui/bitmap.h>
#include <huxerui/environment.h>
#include <huxerui/indication.h>
#include <huxerui/layout.h>
#include <huxerui/semantics.h>
#include <huxerui/state.h>
#include <huxerui/theme.h>

namespace huxerui::liquidglass {
namespace {

constexpr float control_height = 44.0F;
constexpr Size switch_track_size{61.0F, 27.0F};

struct GlassToolbarEnvironment {
  bool shared_surface = false;

  static GlassToolbarEnvironment Default() { return {}; }
  bool operator==(const GlassToolbarEnvironment&) const = default;
};

struct GlassActionSurface {
  void Configure(ModifierContext& context) const {
    const auto& style = context.GetEnvironment<GlassStyle>();
    if (context.GetEnvironment<GlassToolbarEnvironment>().shared_surface) {
      context.Apply(Background(Color::Transparent()), Shadow{Color::Transparent()});
    } else {
      context.Apply(GlassSurface{.use_theme_tint = true}, Shadow{Color::Transparent()});
    }
    context.Apply(Foreground(style.foreground));
  }
};

void PaintLensSurface(PaintContext& paint, Rect lens, CornerRadii radii, const GlassStyle& style, float opacity) {
  auto fill = style.tint;
  if (style.backdrop == GlassBackdropMode::Solid) {
    fill = style.solid_fill;
    fill.alpha = 1.0F;
  } else {
    if (opacity == 1.0F) {
      if (style.backdrop == GlassBackdropMode::Refraction) {
        static const auto filter = MakeFilter({.blur_sigma = 1.0F, .refraction = 4.0F, .edge_width = 4.0F,
                                               .dispersion = 0.35F, .highlight = 0.64F});
        paint.DrawBackdrop(lens, filter, radii);
      } else {
        paint.DrawBackdrop(lens, BackdropFilter::GaussianBlur(Options{}.blur_sigma), radii);
      }
    }
    fill.alpha *= opacity;
  }
  auto border = style.border;
  border.alpha *= opacity;
  paint.DrawRect(lens, fill, radii);
  paint.DrawBorder(lens, border, StrokeStyle{.width = 1.0F}, radii);
}

void PaintThumb(PaintContext& paint, Rect lens, float progress, float held, float stretch, float opacity,
                const GlassStyle& style) {
  const float width = lens.width;
  const float height = lens.height;
  const CornerRadii radii{std::min(width, height) * 0.5F};
  paint.DrawShadow(lens, Color::Rgb(2, 10, 23, 0.36F * opacity), {}, 4.0F, 0.0F, radii);
  if (style.backdrop != GlassBackdropMode::Refraction) {
    PaintLensSurface(paint, lens, radii, style, opacity);
    return;
  }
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

template <class Control> struct ThemedControl {
  Control control;

  void Configure(ModifierContext& context) const {
    auto resolved = control;
    resolved.style = context.GetEnvironment<GlassStyle>();
    context.Apply(std::move(resolved));
  }
};

struct TextFieldLens {
  GlassStyle style;
  CornerRadii radii;
  float focus_width;
  TextOffset caret;
  bool reduced_motion;
  bool invalid;
  std::string supporting_text;
  TextStyle supporting_style;
  float supporting_spacing;
  bool operator==(const TextFieldLens&) const = default;

  class Extension;
};

class TextFieldLens::Extension final : public NodeExtension {
public:
  Extension(ViewNode&, const TextFieldLens& lens) : lens_(lens) {}

  void Update(ViewNode& node, const TextFieldLens& lens) {
    const bool moved = lens.caret != lens_.caret;
    if (lens.supporting_text != lens_.supporting_text || lens.supporting_style != lens_.supporting_style ||
        lens.supporting_spacing != lens_.supporting_spacing) {
      supporting_width_ = -1.0F;
    }
    lens_ = lens;
    if (!CanRipple()) wave_.Set(1.0F);
    else if (moved && node.IsFocused() && !wave_.IsRunning()) Ripple();
    InvalidatePaint(PaintInvalidation::Content);
  }

  void OnInteraction(ViewNode& node, const InteractionState& state, const std::optional<InteractionEvent>& event) override {
    const bool entered = state.focused && !focused_;
    // Editing keys can set focus_visible after a pointer has already focused the field.
    if (entered || !state.focus_visible) show_focus_ring_ = state.focus_visible;
    focused_ = state.focused;
    if (!state.enabled || !focused_) wave_.Set(1.0F);
    if (event && event->type == InteractionEvent::Type::Press && event->position && node.Bounds().width > 0.0F) {
      origin_ = std::clamp(event->position->x / node.Bounds().width, 0.0F, 1.0F);
      if (state.enabled && CanRipple()) Ripple();
    } else if (entered && CanRipple()) {
      Ripple();
    }
    InvalidatePaint(PaintInvalidation::Content);
  }

  FrameResult OnFrame(ViewNode&, const FrameInfo& frame) override {
    const auto motion = wave_.Advance(frame);
    if (motion.changed) InvalidatePaint(PaintInvalidation::Content);
    return {.needs_frame = motion.needs_frame};
  }

  PaintInvalidation PrepareGeometry(ViewNode& node, TextMeasurer& measurer) override {
    Rect editor = node.Bounds();
    if (!lens_.supporting_text.empty()) {
      const float width = std::max(1.0F, node.ContentBounds().width);
      if (width != supporting_width_) {
        const auto metrics = measurer.MeasureText(lens_.supporting_text, lens_.supporting_style, width,
                                                  TextLayoutOptions{.wrap = TextWrap::Word});
        supporting_height_ = metrics.size.height + std::max(0.0F, lens_.supporting_spacing);
        supporting_width_ = width;
      }
      // Keep the glass rim on the editor when TextField adds a supporting line.
      editor.height = std::max(std::min(control_height, editor.height), editor.height - supporting_height_);
    }
    if (editor == editor_) return PaintInvalidation::None;
    editor_ = editor;
    return PaintInvalidation::Content;
  }

  void PaintBehindContent(const ViewNode& node, PaintContext& paint) const override {
    const Rect box = editor_;
    if (box.IsEmpty()) return;
    const auto& style = lens_.style;
    const auto& radii = lens_.radii;
    const float opacity = node.IsEnabled() ? 1.0F : 0.48F;
    const auto error_tint = [&](Color color, float strength) {
      const auto& error = style.error;
      const float amount = lens_.invalid ? strength * error.alpha * opacity : 0.0F;
      return Color{std::lerp(color.red, error.red, amount), std::lerp(color.green, error.green, amount),
                   std::lerp(color.blue, error.blue, amount), color.alpha};
    };
    if (style.backdrop == GlassBackdropMode::Solid) {
      auto fill = error_tint(style.solid_fill, 0.09F);
      fill.alpha = 1.0F;
      paint.DrawRect(box, fill, radii);
    } else {
      const auto filter = style.backdrop == GlassBackdropMode::Refraction
          ? optics::TextFieldFilter(origin_, wave_.Value()) : BackdropFilter::GaussianBlur(Options{}.blur_sigma);
      paint.DrawBackdrop(box, filter, radii);
      auto tint = style.tint;
      tint.alpha *= 0.60F;
      auto edge_tint = tint;
      edge_tint.alpha *= 0.42F;
      paint.DrawRect(box, LinearGradient{
          .start = {0.5F, 0.0F}, .end = {0.5F, 1.0F},
          .stops = {{0.0F, edge_tint}, {0.22F, tint}, {0.78F, error_tint(tint, 0.30F)}, {1.0F, edge_tint}},
      }, radii);
      const float progress = wave_.Value();
      if (progress > 0.0F && progress < 1.0F) {
        // The caustics travel with the two fronts in the backdrop shader.
        const float travel = std::min(220.0F, box.width) * progress;
        const float lift = std::min(6.0F, box.height * 0.15F) * std::min(1.0F, progress * 10.0F) * (1.0F - progress);
        const float span = std::min(34.0F, box.width * 0.20F);
        const float y = box.y + box.height - 2.0F;
        auto reflection = lens_.invalid ? style.error : style.focus;
        reflection.alpha *= 0.46F * opacity * (1.0F - progress);
        paint.PushClip(box, radii);
        for (float direction : {-1.0F, 1.0F}) {
          const float x = box.x + box.width * origin_ + direction * travel;
          Path crest;
          crest.MoveTo({x - span, y}).CubicTo({x - span * 0.45F, y}, {x, y - 2.0F * lift}, {x + span, y})
              .CubicTo({x, y - 0.65F * lift}, {x - span * 0.45F, y + 0.5F}, {x - span, y}).Close();
          paint.FillPath(std::move(crest), reflection);
        }
        paint.PopClip();
      }
    }
    if (show_focus_ring_ && lens_.focus_width > 0.0F) {
      paint.DrawBorder(box, style.focus, StrokeStyle{.width = lens_.focus_width}, radii);
    }
  }

private:
  bool CanRipple() const { return !lens_.reduced_motion && lens_.style.backdrop == GlassBackdropMode::Refraction; }

  void Ripple() {
    wave_.Set(0.0F);
    wave_.AnimateTo(1.0F, TweenSpec{.duration = 0.62, .easing = Easing::EaseOut});
  }

  TextFieldLens lens_;
  MotionController wave_{1.0F};
  Rect editor_;
  float supporting_width_ = -1.0F;
  float supporting_height_ = 0.0F;
  float origin_ = 0.08F;
  bool focused_ = false;
  bool show_focus_ring_ = false;
};

struct CheckboxGlass {
  static constexpr float size = 22.0F;
  bool checked;
  GlassStyle style;
  bool operator==(const CheckboxGlass&) const = default;

  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode& node, const CheckboxGlass& box)
        : progress_(box.checked ? 1.0F : 0.0F), style_(box.style), enabled_(node.IsEnabled()) {}

    void Update(ViewNode&, const CheckboxGlass& box) {
      style_ = box.style;
      progress_.AnimateTo(box.checked ? 1.0F : 0.0F, SpringSpec{.stiffness = 440.0F, .damping_ratio = 0.65F});
      InvalidatePaint(PaintInvalidation::Content);
    }

    void OnInteraction(ViewNode&, const InteractionState& state, const std::optional<InteractionEvent>&) override {
      if (enabled_ == state.enabled) return;
      enabled_ = state.enabled;
      InvalidatePaint(PaintInvalidation::Content);
    }

    FrameResult OnFrame(ViewNode&, const FrameInfo& frame) override {
      const auto motion = progress_.Advance(frame);
      if (motion.changed) InvalidatePaint(PaintInvalidation::Content);
      return {.needs_frame = motion.needs_frame};
    }

    void PaintBehindContent(const ViewNode& node, PaintContext& paint) const override {
      const auto bounds = node.ContentBounds();
      const float extent = std::min({CheckboxGlass::size, bounds.width, bounds.height});
      if (extent <= 0.0F) return;
      const float phase = std::clamp(progress_.Value(), 0.0F, 1.0F);
      const float side = extent * (1.0F - 0.14F * std::sin(3.14159265F * progress_.Value()));
      const Rect box{bounds.x + (extent - side) * 0.5F, bounds.y + (bounds.height - side) * 0.5F, side, side};
      const CornerRadii radii{side * 0.36F};
      const float opacity = enabled_ ? 1.0F : 0.48F;
      const bool solid = style_.backdrop == GlassBackdropMode::Solid;
      if (!solid) paint.DrawShadow(box, Color::Rgb(3, 10, 24, 0.24F * opacity), {0.0F, 1.0F}, 2.0F, 0.0F, radii);
      PaintLensSurface(paint, box, radii, style_, opacity);
      auto fill = style_.selected_fill;
      fill.alpha *= phase * opacity;
      paint.DrawRect(box, fill, radii);
      if (solid) {
        auto border = style_.border;
        border.alpha *= phase * opacity;
        paint.DrawBorder(box, border, StrokeStyle{.width = 1.25F}, radii);
      }
      if (!solid) {
        paint.DrawRect(box, LinearGradient{
            .start = {0.36F, 0.0F}, .end = {0.64F, 1.0F},
            .stops = {{0.0F, Color::Rgb(246, 251, 255, (0.22F + 0.16F * phase) * opacity)},
                      {0.45F, Color::Transparent()}, {1.0F, Color::Rgb(210, 235, 252, 0.12F * opacity)}},
        }, radii);
        Path glint;
        glint.MoveTo({box.x + side * 0.12F, box.y + side * 0.34F})
            .CubicTo({box.x + side * 0.16F, box.y + side * 0.15F},
                     {box.x + side * 0.29F, box.y + side * 0.10F},
                     {box.x + side * 0.47F, box.y + side * 0.10F});
        paint.StrokePath(std::move(glint), Color::Rgb(245, 251, 255, 0.58F * opacity),
                         StrokeStyle{.width = side * 0.038F, .cap = StrokeCap::Round});
      }
      if (phase == 0.0F) return;

      const float y = box.y + side * 0.12F * (1.0F - phase);
      Path mark;
      mark.MoveTo({box.x + side * 0.26F, y + side * 0.51F})
          .LineTo({box.x + side * 0.44F, y + side * 0.67F})
          .LineTo({box.x + side * 0.75F, y + side * 0.35F});
      auto ink = style_.foreground;
      ink.alpha *= phase * opacity;
      paint.StrokePath(mark, ink, StrokeStyle{.width = side * 0.09F, .cap = StrokeCap::Round, .join = StrokeJoin::Round});
    }

  private:
    MotionController progress_;
    GlassStyle style_;
    bool enabled_;
  };
};

struct SwitchGlass {
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode&, const SwitchGlass& glass) : position_(glass.checked ? 1.0F : 0.0F), style_(glass.style) {}

    void Update(ViewNode&, const SwitchGlass& glass) {
      if (style_ != glass.style) {
        style_ = glass.style;
        InvalidatePaint(PaintInvalidation::Foreground);
      }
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
      PaintThumb(paint, lens, progress, held, stretch, opacity, style_);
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
      const StrokeStyle mark_stroke{.width = 1.15F, .cap = StrokeCap::Round};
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
    GlassStyle style_;
    bool reduced_motion_ = false;
  };

  bool checked;
  GlassStyle style{};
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
        : value_(slider.value), range_(slider.range), style_(slider.style), enabled_(node.IsEnabled()) {}

    void Update(ViewNode&, const SliderGlass& slider) {
      cancel_pending_ |= pointer_.has_value() && range_ != slider.range;
      value_ = slider.value;
      range_ = slider.range;
      style_ = slider.style;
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
      PaintThumb(paint, thumb, progress, held, 0.0F, opacity, style_);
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
    GlassStyle style_;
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
  GlassStyle style{};
  bool operator==(const SliderGlass&) const = default;
};

constexpr float droplet_margin = 1.0F;
constexpr float droplet_refraction = 20.0F;
constexpr float droplet_dispersion = 0.85F;

struct SegmentLens {
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode&, const SegmentLens& lens)
        : position_(static_cast<float>(lens.selected)), count_(lens.count), style_(lens.style) {}

    void Update(ViewNode&, const SegmentLens& lens) {
      const float target = static_cast<float>(lens.selected);
      if (count_ != lens.count) position_.Set(target);
      else if (position_.Target() != target) {
        position_.AnimateTo(target, SpringSpec{.stiffness = 320.0F, .damping_ratio = 0.72F});
      }
      count_ = lens.count;
      style_ = lens.style;
      InvalidatePaint(PaintInvalidation::Both);
    }

    FrameResult OnFrame(ViewNode&, const FrameInfo& frame) override {
      const auto motion = position_.Advance(frame);
      if (motion.changed || motion.needs_frame) InvalidatePaint(PaintInvalidation::Both);
      return {.needs_frame = motion.needs_frame};
    }

    void PaintBehindContent(const ViewNode& node, PaintContext& paint) const override {
      const Rect lens = Bounds(node);
      if (lens.IsEmpty()) return;
      const CornerRadii radii{0.5F * std::min(lens.width, lens.height)};
      paint.DrawShadow(lens, Color::Rgb(3, 10, 24, 0.28F), {0.0F, 1.0F}, 2.0F, 0.0F, radii);
      if (style_.backdrop == GlassBackdropMode::Solid) {
        paint.DrawRect(lens, style_.selected_fill, radii);
        paint.DrawBorder(lens, style_.border, StrokeStyle{.width = 1.25F}, radii);
        return;
      }
      paint.DrawRect(lens, LinearGradient{
          .start = {0.36F, 0.0F}, .end = {0.64F, 1.0F},
          .stops = {{0.0F, Color::Rgb(246, 251, 255, 0.45F)}, {0.32F, style_.selected_fill},
                    {0.72F, style_.hover}, {1.0F, style_.selected_fill}},
      }, radii);
      paint.DrawBorder(lens, style_.border, StrokeStyle{.width = 1.0F}, radii);
    }

    void PaintAboveContent(const ViewNode& node, PaintContext& paint) const override {
      if (style_.backdrop != GlassBackdropMode::Refraction) return;
      const Rect lens = Bounds(node);
      if (lens.IsEmpty()) return;
      static const auto filter = MakeFilter({.blur_sigma = 0.0F, .refraction = 7.0F, .edge_width = 6.0F,
                                             .dispersion = 0.55F, .highlight = 0.60F});
      paint.DrawBackdrop(lens, filter, CornerRadii{0.5F * std::min(lens.width, lens.height)});
    }

  private:
    Rect Bounds(const ViewNode& node) const {
      const auto bounds = node.ContentBounds();
      const float slot = bounds.width / static_cast<float>(count_);
      const float inset = std::min({3.0F, slot * 0.12F, bounds.height * 0.12F});
      const float velocity = position_.Velocity();
      const float speed = std::min(1.0F, std::abs(velocity) * 0.12F);
      const float stretch = speed * std::min(slot * 0.35F, bounds.height * 0.72F);
      const float width = std::min(bounds.width - 2.0F * inset, slot - 2.0F * inset + stretch);
      const float height = (bounds.height - 2.0F * inset) * (1.0F - speed * 0.15F);
      const float center = (position_.Value() + 0.5F) * slot - std::copysign(stretch * 0.35F, velocity);
      const float x = std::clamp(center - width * 0.5F, inset, std::max(inset, bounds.width - inset - width));
      return {bounds.x + x, bounds.y + (bounds.height - height) * 0.5F, width, height};
    }

    MotionController position_;
    std::size_t count_;
    GlassStyle style_;
  };

  std::size_t selected;
  std::size_t count;
  GlassStyle style;
  bool operator==(const SegmentLens&) const = default;
};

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
  // The rim band and inward vector have magnitude at most one, so bend and fringe bound the furthest sample.
  const float bend = std::min(1.0F, 0.38F + 0.57F * lift + 0.20F * std::abs(taper));
  const float outsets = droplet_refraction * bend + droplet_dispersion * lift;
  return BackdropFilter::FromShader(shader, parameters, {.outsets = EdgeInsets::All(outsets)});
}

struct SelectionRequested : Event<void(std::size_t)> {};
struct PreviewTargetChanged : Event<void(std::optional<std::size_t>)> {};

struct TabIndicator {
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode&, const TabIndicator& indicator)
        : selected_(indicator.selected), count_(indicator.count), style_(indicator.style),
          left_(static_cast<float>(selected_)), right_(static_cast<float>(selected_) + 1.0F) {}

    void Update(ViewNode&, const TabIndicator& indicator) {
      if (style_ != indicator.style) {
        style_ = indicator.style;
        InvalidatePaint(PaintInvalidation::Both);
      }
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
        InvalidateIndicator();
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
      if (changed) InvalidateIndicator();
      return {.needs_frame = left.needs_frame || right.needs_frame || lift.needs_frame || bend.needs_frame};
    }

    void PaintBehindContent(const ViewNode& node, PaintContext& paint) const override {
      if (style_.backdrop != GlassBackdropMode::Refraction) PaintIndicator(node, paint);
    }

    void PaintAboveContent(const ViewNode& node, PaintContext& paint) const override {
      if (style_.backdrop == GlassBackdropMode::Refraction) PaintIndicator(node, paint);
    }

  private:
    void InvalidateIndicator() {
      InvalidatePaint(style_.backdrop == GlassBackdropMode::Refraction ? PaintInvalidation::Foreground
                                                                       : PaintInvalidation::Content);
    }

    void PaintIndicator(const ViewNode& node, PaintContext& paint) const {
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
      const Rect lens{bounds.x + (center - half_width) * slot - width_gain,
                      bounds.y - expansion + (drag_offset_y_ - 2.0F) * lift,
                      2.0F * half_width * slot + width_gain * 2.0F, bounds.height + expansion * 2.0F};
      if (style_.backdrop == GlassBackdropMode::Refraction) {
        paint.DrawBackdrop(lens, TabGlass(direction, lift));
      } else {
        PaintLensSurface(paint, lens, CornerRadii{0.5F * std::min(lens.width, lens.height)}, style_, 1.0F);
      }
    }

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
    GlassStyle style_;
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
  GlassStyle style;

  bool operator==(const TabIndicator&) const = default;
};

} // namespace

void GlassPress::Configure(ModifierContext& context) const {
  const auto& style = context.GetEnvironment<GlassStyle>();
  context.Apply(Indication{
      .focus = IndicationLayer{.border = Border{.color = style.focus, .width = 2.0F}},
      .hover = IndicationLayer{
          .fill = style.hover,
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
      GlassActionSurface{}, GlassPress{}, CornerRadius(25.0F), Frame{.height = 48.0F}
  );
}

[[huxerui::composable]]
View GlassTextField(StringVariant label, TextEditingValue value,
                    std::function<void(const TextEditingValue&)> on_changed, GlassTextFieldOptions options) {
  if (!on_changed) throw std::invalid_argument("HuxerUI LiquidGlass text field requires a change handler");
  const auto& style = UseEnvironment<GlassStyle>();
  auto field = UseEnvironment<TextFieldStyle>();
  const auto& tokens = UseTheme();
  const CornerRadii radii{tokens.shapes.full};
  const float focus_width = field.focused_border_width;
  const bool invalid = options.validation.IsInvalid();
  const bool has_supporting_text = invalid || options.validation.status == ValidationStatus::Pending;
  auto rim = style.border;
  if (style.backdrop != GlassBackdropMode::Solid) rim.alpha *= 0.60F;
  field.label_placement = TextFieldLabelPlacement::Hidden;
  field.focused_border_width = field.border_width;
  field.outlined = {
      .background = Color::Transparent(),
      .disabled_background = Color::Transparent(),
      .border = rim,
      .hovered_border = style.border,
      .focused_border = rim,
      .disabled_border = style.border,
      .corner_radii = radii,
      .minimum_height = control_height,
  };
  field.outlined.disabled_border.alpha *= 0.48F;
  field.padding.left = std::max(field.padding.left, 14.0F);
  field.padding.right = std::max(field.padding.right, 14.0F);
  field.text_style.foreground = style.foreground;
  field.placeholder_style.foreground = style.foreground;
  field.placeholder_style.foreground.alpha *= 0.72F;
  field.disabled_text = style.foreground;
  field.disabled_text.alpha *= 0.48F;
  field.disabled_placeholder = field.disabled_text;
  field.disabled_supporting_text = field.disabled_text;
  field.caret = style.focus;
  field.error_caret = style.error;
  field.composition = style.foreground;
  field.selection = style.focus;
  field.selection.alpha *= 0.30F;
  field.validation_error = rim;
  field.validation_border_width = field.border_width;
  field.focused_validation_border_width = field.border_width;
  field.validation_text_style.foreground = style.error;
  const TextFieldLens lens{
      style, radii, focus_width, value.selection.active, tokens.motion.reduced_motion, invalid,
      has_supporting_text ? UseString(options.validation.message) : std::string{},
      field.validation_text_style, field.validation_spacing,
  };
  ThemeDefinition theme;
  theme.Set(std::move(field));
  auto editor = TextField(std::move(value))
      .Label(label).Placeholder(std::move(label))
      .Variant(TextFieldVariant::Outlined).LineLimits(TextFieldLineLimits::SingleLine())
      .Validation(std::move(options.validation)).OnChanged(std::move(on_changed));
  if (options.on_submitted) editor = std::move(editor).OnSubmitted(std::move(options.on_submitted));
  return Theme(std::move(theme), std::move(editor).With(CornerRadius(radii), lens));
}

View GlassIconButton(ImageVariant icon, StringVariant semantic_label) {
  return IconButton(std::move(icon), std::move(semantic_label)).With(
      GlassActionSurface{}, GlassPress{}, CornerRadius(22.0F), Frame{.width = control_height, .height = control_height}
  );
}

View GlassToolbar(std::vector<View> actions) {
  return ProvideEnvironment(GlassToolbarEnvironment{true}, Row(std::move(actions)).With(
      Padding(4.0F), Spacing(2.0F), CrossAlign(CrossAxisAlignment::Center),
      CornerRadius(28.0F), GlassSurface{.use_theme_tint = true}
  ));
}

[[huxerui::composable]]
View GlassSegmentedButton(std::vector<StringVariant> labels, std::size_t selected,
                          std::function<void(std::size_t)> on_changed) {
  if (!on_changed) throw std::invalid_argument("HuxerUI LiquidGlass segmented button requires a change handler");
  const auto& style = UseEnvironment<GlassStyle>();
  const auto count = labels.size();
  const Indication indication{
      .focus = IndicationLayer{.border = Border{.color = style.focus, .width = 2.0F}},
      .hover = IndicationLayer{.fill = style.hover, .placement = IndicationPlacement::BehindContent},
  };
  constexpr float radius = 18.0F;
  auto tokens = UseTheme();
  tokens.interactions.focus_ring.color = style.focus;
  ThemeDefinition theme(std::move(tokens));
  theme.Set(SegmentedButtonStyle{
      .corner_radii = CornerRadii{radius},
      .background = Color::Transparent(),
      .selected_background = Color::Transparent(),
      .label_style = TextStyle{Font::System(13.0F), style.foreground},
      .selected_label = style.foreground,
      .border = Border{.width = 0.0F},
      .selected_border = Border{.width = 0.0F},
      .padding = EdgeInsets::Symmetric(8.0F, 6.0F),
      .minimum_height = 2.0F * radius,
      .indication = indication,
      .selected_indication = indication,
  });
  return Theme(std::move(theme), SegmentedButton(std::move(labels), selected)
      .OnChanged(std::move(on_changed))
      .With(GlassSurface{.use_theme_tint = true}, CornerRadius(radius), SegmentLens{selected, count, style}));
}

[[huxerui::composable]]
View GlassCheckbox(StringVariant label, bool checked, std::function<void(bool)> on_changed) {
  if (!on_changed) throw std::invalid_argument("HuxerUI LiquidGlass checkbox requires a change handler");
  const auto& style = UseEnvironment<GlassStyle>();
  auto tokens = UseTheme();
  tokens.interactions.focus_ring.color = style.focus;
  ThemeDefinition theme(std::move(tokens));
  theme.Set(CheckboxStyle{
      .size = CheckboxGlass::size,
      .minimum_interactive_size = control_height,
      .state_layer_size = CheckboxGlass::size + 4.0F,
      .checked_background = Color::Transparent(),
      .checkmark = Color::Transparent(),
      .unchecked_border = Border{.width = 0.0F},
      .disabled_checked_background = Color::Transparent(),
      .disabled_checkmark = Color::Transparent(),
      .disabled_unchecked_border = Border{.width = 0.0F},
  });
  return Theme(std::move(theme), Checkbox(std::move(label), checked).OnChanged(std::move(on_changed)).With(
      Foreground(style.foreground), CheckboxGlass{checked, style}
  ));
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
      ThemedControl{SwitchGlass{checked}},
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
      ThemedControl{SliderGlass{current, range}},
      Semantics{.label = std::move(label)}
  );
}

[[huxerui::composable]]
View GlassTabBar(std::vector<GlassTabItem> items, std::size_t selected, std::function<void(std::size_t)> on_changed) {
  const auto count = items.size();
  if (count == 0 || selected >= count || !on_changed) {
    throw std::invalid_argument("HuxerUI LiquidGlass tabs require items, a valid selection, and a change handler");
  }
  const auto& style = UseEnvironment<GlassStyle>();
  auto bar_fill = style.tab_bar_fill;
  if (style.backdrop == GlassBackdropMode::Solid) bar_fill.alpha = 1.0F;
  const bool refracts = style.backdrop == GlassBackdropMode::Refraction;
  const auto selected_color = refracts ? Color::Rgb(158, 255, 231) : style.foreground;
  const auto pressed = refracts ? IndicationLayer{.foreground = Color::Rgb(193, 255, 240)}
                                : IndicationLayer{.fill = style.hover, .placement = IndicationPlacement::BehindContent};
  auto preview = UseState(std::optional<std::size_t>{});
  const auto target = preview->value_or(selected);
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
            Foreground(index == visible_target ? selected_color : Color::Rgb(214, 229, 246)),
            Indication{.press = pressed},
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
          Background(bar_fill),
          Border{.color = Color::Rgb(235, 247, 255, 0.28F)},
          CornerRadius(31.0F),
          TabIndicator{selected, count, style},
          Semantics{.role = SemanticRole::TabList}
      );
}

} // namespace huxerui::liquidglass
