#pragma once

/// @file
/// @brief Liquid glass materials, controls, and anchored menus for HuxerUI.
///
/// Include <huxerui/liquidglass.h> and link HuxerUI::LiquidGlass. Use the controls directly or compose a custom
/// control with GlassSurface and GlassPress. Refraction requires shader support and a readable backdrop.

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <huxerui/animation.h>
#include <huxerui/layer.h>
#include <huxerui/modifier.h>
#include <huxerui/paint.h>
#include <huxerui/presentation.h>
#include <huxerui/view.h>

namespace huxerui::liquidglass {

/// @brief Optical parameters for a rounded rectangular glass surface.
///
/// All values must be finite and nonnegative. Distances are measured in logical pixels.
struct Options {
  /// Standard deviation of the background blur. Zero samples the unblurred background.
  float blur_sigma = 4.0F;
  /// Maximum displacement of the refracted sample.
  float refraction = 8.0F;
  /// Width of the refracting rim. Zero leaves only the background blur.
  float edge_width = 12.0F;
  /// Maximum additional displacement of the red and blue samples. Zero disables the color separation.
  float dispersion = 0.75F;
  /// Strength of the directional rim highlight in the range [0, 1].
  float highlight = 0.18F;
};

/// @brief Creates a reusable filter for Backdrop or PaintContext::DrawBackdrop().
///
/// Set the destination bounds and corner radii when applying the filter. If the shader cannot run, the renderer
/// can use the requested Gaussian blur or leave the backdrop unchanged when it cannot read the source pixels.
/// @param options Optical parameters for the blur, refraction, and rim.
/// @return A filter value that can be applied to multiple surfaces.
/// @throws std::invalid_argument If an option violates its documented range or the sampling range is not finite.
BackdropFilter MakeFilter(Options options = {});

/// @brief A modifier that applies a glass backdrop, translucent tint, and fine border.
///
/// Apply with View::With(). Use CornerRadius to shape the backdrop and border. The tint and border also draw when
/// the backdrop is unavailable.
struct GlassSurface {
  /// Optical settings passed to MakeFilter() when the modifier is applied.
  Options optics{.blur_sigma = 3.0F, .refraction = 7.0F, .edge_width = 10.0F,
                 .dispersion = 0.35F, .highlight = 0.44F};
  /// Overlay color drawn between the filtered backdrop and the View's content.
  Color tint = Color::Rgb(18, 22, 36, 0.18F);

  /// Applies the material during modifier configuration. Invalid optics are reported by MakeFilter().
  void Configure(ModifierContext& context) const;
};

/// @brief Adds a contact highlight and spring scale to an existing interactive View.
///
/// Apply with View::With() to a View that already has activation behavior. The modifier replaces its indication
/// with a glass hover fill and reacts to pointer and keyboard presses. Layout size and activation stay with the
/// host View. Reduced motion suppresses the scale while keeping the highlight.
struct GlassPress {
  /// Retained interaction and painting behavior managed by HuxerUI.
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode&, const GlassPress&);
    void Update(ViewNode&, const GlassPress&);
    void OnInteraction(ViewNode&, const InteractionState&, const std::optional<InteractionEvent>&) override;
    FrameResult OnFrame(ViewNode&, const FrameInfo&) override;
    void PaintBehindContent(const ViewNode&, PaintContext&) const override;

  private:
    MotionController scale_{1.0F};
    MotionController light_;
    std::optional<Point> origin_;
    bool pressed_ = false;
  };

  /// Applies the glass indication during modifier configuration.
  void Configure(ModifierContext& context) const;

  bool operator==(const GlassPress&) const = default;
};

/// @brief Presents a glass action button with a press highlight and spring scale.
///
/// Bind activation with View::OnClick() and use Enabled to control availability. The button uses the standard
/// HuxerUI button behavior for pointer, keyboard, and accessibility activation.
/// @param label Visible label and accessible name of the action.
/// @return A button View ready to compose.
View GlassButton(StringVariant label);

/// @brief Presents a labeled glass switch whose checked value is owned by the caller.
///
/// Activating the switch requests the opposite of the supplied checked value. Pass the accepted value back on
/// recomposition to move the thumb. The entire row is an activation target, and reduced motion snaps the thumb.
/// @param label Visible label and accessible name of the switch.
/// @param checked Current authoritative checked value.
/// @param on_changed Handler that receives the requested checked value.
/// @return A focusable switch View with checked semantics.
/// @throws std::invalid_argument If on_changed is empty.
View GlassSwitch(StringVariant label, bool checked, std::function<void(bool)> on_changed);

/// @brief Defines the bounds and optional step of a GlassSlider().
struct GlassSliderRange {
  /// Inclusive finite lower endpoint and the origin for quantization.
  float minimum = 0.0F;
  /// Inclusive finite upper endpoint. Must be greater than minimum.
  float maximum = 1.0F;
  /// Positive finite step for value proposals. Leave empty for continuous pointer input and keyboard or accessibility
  /// increments of one percent of the range. Both endpoints remain reachable when a step is set.
  std::optional<float> step;

  bool operator==(const GlassSliderRange&) const = default;
};

/// @brief Presents a horizontal glass slider whose value is owned by the caller.
///
/// Pointer dragging and track clicks propose values. With focus, the arrow keys adjust the value and Home and End
/// select the endpoints. Accessibility can set or adjust the same value. Pass accepted proposals back through value.
/// Bind SliderEvents::Started, SliderEvents::Committed, or SliderEvents::Canceled with View::On() to observe the
/// adjustment. A commit reports the final proposal. Canceling a drag leaves any accepted value in place.
/// @param label Accessible name of the slider. Compose a Text separately for a visible label.
/// @param value Current finite value. Display clamps it to the range without snapping it to the step.
/// @param on_changed Handler that receives each new constrained proposal.
/// @param range Inclusive bounds and optional step. Defaults to a continuous [0, 1] range.
/// @return A focusable slider View with range semantics.
/// @throws std::invalid_argument If value is not finite, range is invalid, or on_changed is empty.
/// @code{.cpp}
/// auto volume = huxerui::UseState(50.0F);
/// return huxerui::liquidglass::GlassSlider("Volume", volume, [volume](float next) { volume = next; },
///                                         {.minimum = 0.0F, .maximum = 100.0F, .step = 5.0F});
/// @endcode
View GlassSlider(StringVariant label, float value, std::function<void(float)> on_changed, GlassSliderRange range = {});

/// @brief Content for one tab in a GlassTabBar().
struct GlassTabItem {
  /// Visible text and accessible name of the tab.
  StringVariant label;
  /// Optional decorative View above the label. Text and vector image icons can inherit the tab's current foreground.
  std::optional<View> icon;
};

/// @brief Presents equal-width navigation tabs with a movable glass selection indicator.
///
/// The indicator follows a drag and previews the target. Releasing the drag, activating a tab, or navigating with
/// Left and Right while a tab has focus requests a new index. The indicator settles at the supplied selection.
/// On shader-capable renderers it refracts nearby labels and icons. Call from the application or another composable.
/// @param items Nonempty list of tab content in display order.
/// @param selected Current authoritative zero-based index.
/// @param on_changed Handler that receives a requested zero-based index.
/// @return The tab bar View.
/// @throws std::invalid_argument If items is empty, selected is out of range, or on_changed is empty.
View GlassTabBar(std::vector<GlassTabItem> items, std::size_t selected, std::function<void(std::size_t)> on_changed);

/// @brief One action in a glass menu.
struct GlassMenuItem {
  /// Visible label and accessible name of the action.
  StringVariant label;
  /// Handler called after dismissing the menu on activation. Required for enabled items.
  std::function<void()> on_click;
  /// Whether the item can receive focus or activate. Disabled items stay visible.
  bool enabled = true;
};

/// @brief Creates the content factory for a glass action menu.
///
/// Present it with PopupHandle::Show(). Set PopupOptions::trap_focus to keep focus within the menu. Up and Down
/// move among enabled items. Entry and item activation animate, and the item's handler runs after dismissal.
/// Use ShowGlassMenu() to animate outside presses and cancellation as well.
/// @param items Nonempty list of actions in display order.
/// @return A factory that retains the supplied items.
/// @throws std::invalid_argument If items is empty or an enabled item has no callback.
PopupFactory GlassMenu(std::vector<GlassMenuItem> items);

/// @brief Tracks the presentation bounds of the trigger for a glass menu.
///
/// Create with UseGlassMenuAnchor(), then bind to one trigger with View::With(). The trigger must be mounted in the
/// same window as the popup when ShowGlassMenu() is called.
class GlassMenuAnchor {
public:
  /// Retained geometry tracking managed by HuxerUI.
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode&, const GlassMenuAnchor& anchor);
    void Update(ViewNode&, const GlassMenuAnchor& anchor);
    PaintInvalidation PrepareGeometry(ViewNode& node, TextMeasurer&) override;

  private:
    std::shared_ptr<Rect> bounds_;
  };

  /// Binds the trigger handle during modifier configuration.
  void Configure(ModifierContext& context) const;
  bool operator==(const GlassMenuAnchor&) const = default;

private:
  GlassMenuAnchor(ViewHandle target, std::shared_ptr<Rect> bounds);

  ViewHandle target_;
  std::shared_ptr<Rect> bounds_;

  friend GlassMenuAnchor UseGlassMenuAnchor();
  friend LayerId ShowGlassMenu(const PopupHandle&, const GlassMenuAnchor&, std::vector<GlassMenuItem>, PopupOptions);
};

/// @brief Retains a glass menu anchor in the active window composition.
/// @return A modifier to attach to the View that opens the menu.
/// @throws std::logic_error If there is no active window composition.
GlassMenuAnchor UseGlassMenuAnchor();

/// @brief Shows a glass action menu positioned relative to a mounted View.
///
/// The menu animates on entry and item activation. When enabled by the popup options, outside presses and cancel
/// requests also animate the dismissal. Set PopupOptions::on_dismiss_request to handle those requests yourself.
/// Motion honors the window's reduced-motion setting.
/// @param popup Popup presenter for the window that owns the anchor.
/// @param anchor Handle bound to the mounted View that positions the menu.
/// @param items Nonempty list of actions in display order.
/// @param options Popup placement, focus, and dismissal policy. The default traps focus.
/// @return Identifier of the presented popup layer.
/// @throws std::invalid_argument If items is empty, an enabled item has no callback, or placement values are invalid.
/// @throws std::logic_error If the anchor is unavailable or belongs to another window, or the call is off the UI thread.
LayerId ShowGlassMenu(
    const PopupHandle& popup,
    const ViewHandle& anchor,
    std::vector<GlassMenuItem> items,
    PopupOptions options = {.trap_focus = true}
);

/// @brief Shows a glass menu that grows from and retracts toward the mounted trigger.
///
/// Uses the same placement, dismissal policy, and reduced-motion handling as the ViewHandle overload.
/// @param popup Popup presenter for the window that owns the trigger.
/// @param anchor Anchor created with UseGlassMenuAnchor() and attached to the mounted trigger.
/// @param items Nonempty list of actions in display order.
/// @param options Popup placement, focus, and dismissal policy. The default traps focus.
/// @return Identifier of the presented popup layer.
/// @throws std::invalid_argument If items is empty, an enabled item has no callback, or placement values are invalid.
/// @throws std::logic_error If the trigger is unavailable or belongs to another window, or the call is off the UI thread.
LayerId ShowGlassMenu(
    const PopupHandle& popup,
    const GlassMenuAnchor& anchor,
    std::vector<GlassMenuItem> items,
    PopupOptions options = {.trap_focus = true}
);

} // namespace huxerui::liquidglass
