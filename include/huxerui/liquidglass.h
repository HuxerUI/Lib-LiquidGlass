#pragma once

/// @file
/// @brief Liquid glass materials, controls, and presentations for HuxerUI.
///
/// Include <huxerui/liquidglass.h> and link HuxerUI::LiquidGlass, or import LiquidGlass in an mcpp project.
/// Use the ready-made controls or compose a custom control with GlassSurface and GlassPress. Supply a GlassStyle
/// through the active theme to configure glass actions, toolbars, tab bars, and popovers together.
///
/// Refraction requires shader support and a readable backdrop. A backdrop filter samples pixels already drawn in
/// the same rendering slice. The surface tint and border are composed independently of the sampled pixels.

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
#include <huxerui/validation.h>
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
/// Set the destination bounds and corner radii when applying the filter. The filter uses the supplied optical
/// parameters directly. If the shader cannot run, the renderer can use the requested Gaussian blur. An unreadable
/// backdrop leaves the destination pixels intact.
/// @param options Optical parameters for the blur, refraction, and rim.
/// @return A filter value that can be applied to multiple surfaces.
/// @throws std::invalid_argument If an option violates its documented range or the sampling range is not finite.
BackdropFilter MakeFilter(Options options = {});

/// @brief Controls how styled glass surfaces sample the backdrop.
enum class GlassBackdropMode {
  /// Samples the backdrop with the material's refraction shader where supported.
  Refraction,
  /// Samples the backdrop with Gaussian blur using the material's standard deviation.
  Blur,
  /// Draws an opaque fill without sampling the backdrop.
  Solid,
};

/// @brief Inherited appearance for glass surfaces, controls, toolbars, and popovers.
///
/// Install with ThemeDefinition::Set(). The default style is dark. Choose the backdrop mode here and control
/// reduced motion through the window's theme. A custom GlassSurface can opt into the inherited tint and solid fill.
/// @see GlassSurface, GlassBackdropMode
struct GlassStyle {
  /// Sampling mode for glass surfaces, checkboxes, switch and slider thumbs, tab indicators, and popovers.
  GlassBackdropMode backdrop = GlassBackdropMode::Refraction;
  /// Translucent fill applied over the backdrop in refraction and blur modes.
  Color tint = Color::Rgb(18, 22, 36, 0.60F);
  /// Fill color for solid mode. Surfaces render this color at full opacity.
  Color solid_fill = Color::Rgb(24, 31, 48);
  /// Foreground for glass action labels, tintable icons, and menu items.
  Color foreground = Color::White();
  /// Color of the material's outline.
  Color border = Color::Rgb(240, 249, 255, 0.23F);
  /// Outline color for visible keyboard focus on glass actions, menu items, checkboxes, and segmented buttons.
  Color focus = Color::Rgb(177, 225, 255);
  /// Fill shown while a hover-capable pointer targets a glass action or menu item.
  Color hover = Color::Rgb(240, 250, 255, 0.085F);
  /// Rounded fill behind the tabs and selection indicator in GlassTabBar().
  Color tab_bar_fill = Color::Rgb(14, 20, 36, 0.25F);
  /// Fill applied to the checked box and the selected segment, including opacity.
  Color selected_fill = Color::Rgb(177, 225, 255, 0.36F);
  /// Accent color for invalid text fields and destructive dialog action labels.
  Color error = Color::Rgb(255, 170, 176);

  /// @brief Returns the dark style used when no GlassStyle is supplied by the active theme.
  /// @return A dark style with refraction enabled.
  static GlassStyle Default();

  /// @brief Creates a light glass style with a dark foreground and focus outline.
  /// @return A light style with refraction enabled.
  static GlassStyle Light();

  /// @brief Creates a solid style with a black fill, white foreground, and prominent focus outline.
  /// @return A high-contrast style with solid fill enabled.
  static GlassStyle HighContrast();

  bool operator==(const GlassStyle& other) const = default;
};

/// @brief A modifier that applies a glass backdrop, translucent tint, and fine border.
///
/// Apply with View::With(). Use CornerRadius to shape the backdrop and border. The tint and border also draw when
/// the backdrop is unavailable. The inherited GlassStyle supplies the backdrop mode and border.
struct GlassSurface {
  /// Optical settings for refraction mode. Blur mode uses only blur_sigma.
  Options optics{.blur_sigma = 3.0F, .refraction = 7.0F, .edge_width = 10.0F,
                 .dispersion = 0.35F, .highlight = 0.44F};
  /// Overlay color drawn between the filtered backdrop and the View's content.
  Color tint = Color::Rgb(18, 22, 36, 0.18F);
  /// True to use the inherited style's tint and solid fill. With false, solid mode uses tint at full opacity.
  bool use_theme_tint = false;

  /// @brief Applies the filter, fill, and border for the inherited backdrop mode.
  /// @param context Modifier configuration for the current View.
  /// @throws std::invalid_argument If the optical settings used by the active mode are invalid.
  void Configure(ModifierContext& context) const;
};

/// @brief Adds a contact highlight and spring scale to an existing interactive View.
///
/// Apply with View::With() to a View that already has activation behavior. Glass hover and focus feedback replace
/// the existing indication. Pointer and keyboard presses trigger a highlight and a presentation scale, while the
/// host View keeps its activation behavior and layout size. Reduced motion suppresses the scale.
struct GlassPress {
  class Extension final : public NodeExtension {
  public:
    Extension(ViewNode& node, const GlassPress& modifier);
    void Update(ViewNode& node, const GlassPress& modifier);
    void OnInteraction(ViewNode& node, const InteractionState& state,
                       const std::optional<InteractionEvent>& event) override;
    FrameResult OnFrame(ViewNode& node, const FrameInfo& frame) override;
    void PaintBehindContent(const ViewNode& node, PaintContext& paint) const override;

  private:
    MotionController scale_{1.0F};
    MotionController light_;
    std::optional<Point> origin_;
    bool pressed_ = false;
  };

  /// @brief Applies the hover and focus indication from the inherited GlassStyle.
  /// @param context Modifier configuration for the current View.
  void Configure(ModifierContext& context) const;

  bool operator==(const GlassPress& other) const = default;
};

/// @brief Presents a glass action button with a press highlight and spring scale.
///
/// Bind activation with View::OnClick() and use Enabled to control availability. The button uses the standard
/// HuxerUI button behavior for pointer, keyboard, and accessibility activation. Inside GlassToolbar it shares
/// the toolbar's material.
/// @param label Visible label and accessible name of the action.
/// @return A button View ready to compose.
View GlassButton(StringVariant label);

/// @brief Optional validation and submission behavior for GlassTextField().
struct GlassTextFieldOptions {
  /// Current application-owned validation status and supporting message.
  ValidationResult validation;
  /// Handler invoked when the focused editor receives the keyboard's submission action.
  std::function<void()> on_submitted;
};

/// @brief Presents a single-line glass editor with a label shown as its placeholder.
///
/// In refraction mode, focus and caret movement send a short wave along the rim. Reduced motion keeps the rim still.
/// The label remains the accessible name while the field contains text. Pass the accepted editing value back
/// on recomposition to preserve the selection and any provisional input method text.
/// @param label Accessible name and placeholder for the empty field.
/// @param value Current text, selection, and composition.
/// @param on_changed Handler that receives the proposed complete editing value.
/// @param options Application-owned validation status and optional submission handler.
/// @return A text field View with standard HuxerUI editing behavior.
/// @throws std::invalid_argument If on_changed is empty.
View GlassTextField(StringVariant label, TextEditingValue value,
                    std::function<void(const TextEditingValue&)> on_changed, GlassTextFieldOptions options = {});

/// @brief Presents an image-only action with standard HuxerUI activation and glass feedback.
///
/// Supply an accessible name and bind activation with View::OnClick(). Use a vector image for theme tinting.
/// In a GlassToolbar, this button shares the toolbar's material.
/// @param icon Image displayed by the button.
/// @param semantic_label Accessible name describing the action.
/// @return A focusable icon button View ready to compose.
View GlassIconButton(ImageVariant icon, StringVariant semantic_label);

/// @brief Arranges actions horizontally over a single glass surface.
///
/// Accepts arbitrary views, including GlassIconButton and GlassButton. Glass actions retain individual interaction
/// and focus feedback while sharing the toolbar's backdrop.
/// @param actions Child views in layout and keyboard traversal order.
/// @return A horizontal toolbar View with a shared glass surface.
View GlassToolbar(std::vector<View> actions);

/// @brief Presents mutually exclusive text choices on a shared glass surface.
///
/// Uses SegmentedButton's pointer, keyboard, and accessibility behavior. Pass the accepted index back on
/// recomposition. A glass lens stretches toward the accepted selection and snaps into place with reduced motion.
/// The active GlassStyle supplies the backdrop and selection colors.
/// @param labels Nonempty list of visible, accessible labels in display order.
/// @param selected Current zero-based index in labels.
/// @param on_changed Handler that receives a requested index.
/// @return A segmented button View.
/// @throws std::invalid_argument If labels is empty, a label is empty, selected is out of range, or on_changed is empty.
View GlassSegmentedButton(std::vector<StringVariant> labels, std::size_t selected,
                          std::function<void(std::size_t)> on_changed);

/// @brief Presents a controlled selection field with an anchored glass dropdown.
///
/// The trigger and scrollable dropdown follow GlassStyle::backdrop. The current option is marked in the list.
/// Arrow keys move focus among the choices, and cancel closes the dropdown without changing the value.
/// Pass the accepted index back on recomposition.
/// @param label Accessible name of the field.
/// @param options Nonempty list of option labels in display order.
/// @param selected Current zero-based index in options.
/// @param on_changed Handler that receives a requested index.
/// @return A selection field View.
/// @throws std::invalid_argument If options is empty, selected is out of range, or on_changed is empty.
View GlassSelect(StringVariant label, std::vector<StringVariant> options, std::size_t selected,
                 std::function<void(std::size_t)> on_changed);

/// @brief Presents a labeled, independently controlled two-state checkbox.
///
/// Activating the row requests the opposite of checked. Pass the accepted value back on recomposition.
/// The glass box contracts and rebounds as the checkmark appears. Reduced motion snaps to the accepted state.
/// @param label Visible label and accessible name.
/// @param checked Current checked value.
/// @param on_changed Handler that receives the requested value.
/// @return A checkbox View with standard HuxerUI input and accessibility behavior.
/// @throws std::invalid_argument If on_changed is empty.
View GlassCheckbox(StringVariant label, bool checked, std::function<void(bool)> on_changed);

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

  bool operator==(const GlassSliderRange& other) const = default;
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
/// In refraction mode it can refract nearby labels and icons. Blur and solid indicators draw beneath the tab content.
/// Call from the application or another composable.
/// Set GlassStyle::tab_bar_fill in the active theme to customize the rounded background.
/// @param items Nonempty list of tab content in display order.
/// @param selected Current authoritative zero-based index.
/// @param on_changed Handler that receives a requested zero-based index.
/// @return The tab bar View.
/// @throws std::invalid_argument If items is empty, selected is out of range, or on_changed is empty.
View GlassTabBar(std::vector<GlassTabItem> items, std::size_t selected, std::function<void(std::size_t)> on_changed);

/// @brief Selects the appearance of the confirmation action in a glass dialog.
enum class GlassDialogConfirmRole {
  /// Highlights an ordinary confirmation with the glass accent.
  Standard,
  /// Marks a destructive confirmation with GlassStyle::error.
  Destructive,
};

/// @brief Creates the content factory for a modal glass confirmation dialog.
///
/// Present it with DialogHandle::Show() to inherit the window's modal barrier, focus, and dismissal behavior.
/// Set DialogStyle::motion to GlassDialogMotion() in the presenter's theme for the glass dialog transition.
/// Only the confirmation action invokes the callback, after the SDK accepts the dismissal.
/// @param title Visible heading for the decision.
/// @param message Text explaining the effect of confirmation.
/// @param confirm_label Label of the confirmation button.
/// @param cancel_label Label of the cancel button.
/// @param on_confirm Handler invoked once when the dialog is confirmed.
/// @param confirm_role Appearance of the confirmation button.
/// @return A dialog content factory that follows the active GlassStyle.
/// @throws std::invalid_argument If on_confirm is empty.
DialogFactory GlassDialog(StringVariant title, StringVariant message, StringVariant confirm_label,
                         StringVariant cancel_label, std::function<void()> on_confirm,
                         GlassDialogConfirmRole confirm_role = GlassDialogConfirmRole::Standard);

/// @brief Creates a short scale and fade transition for a glass confirmation dialog.
///
/// Set DialogStyle::motion in the active theme before capturing the presenter with UseDialog().
/// The SDK skips the transition when the theme requests reduced motion.
/// @return Motion that expands from the dialog center on entry and contracts on dismissal at center placement.
PresentationMotion GlassDialogMotion();

/// @brief Adapts the SDK bottom-sheet style for floating glass content.
///
/// Set the returned style with ThemeDefinition::Set() before acquiring the presenter with UseBottomSheet().
/// The drag handle stays above the glass panel and uses the SDK's dismissal gesture.
/// @param glass Active glass palette for the drag handle.
/// @param style Base style that supplies the scrim and motion.
/// @return A transparent SDK sheet style with a visible handle and a desktop width limit.
BottomSheetStyle GlassBottomSheetStyle(const GlassStyle& glass, BottomSheetStyle style = BottomSheetStyle::Default());

/// @brief Creates a scrollable glass panel for the SDK's modal bottom sheet.
///
/// Install GlassBottomSheetStyle() in the presenter's theme, then pass the returned factory to BottomSheetHandle::Show().
/// The SDK manages the bottom safe area, modal focus, motion and dismissal. The panel scrolls when its content exceeds
/// the available height. Standard buttons inside the panel inherit a translucent fill and the glass focus color.
/// @param content Nonempty factory that builds the sheet's content with its dismissal context.
/// @return A bottom-sheet factory that uses the active GlassStyle.
/// @throws std::invalid_argument If content is empty.
BottomSheetFactory GlassBottomSheet(BottomSheetFactory content);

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

/// @brief Identifies a presented glass popover and lets its content request animated dismissal.
///
/// The content factory receives this context when its popup is presented. Capture a copy in event handlers
/// that close the popup from the UI thread.
class GlassPopoverContext {
public:
  /// @brief Identifies the layer associated with this context.
  /// @return The identifier assigned to the presented popup layer.
  LayerId Id() const noexcept { return id_; }

  /// @brief Requests animated dismissal from the owning UI thread.
  ///
  /// The first dismissal request takes effect. Later requests and calls on a retired context are ignored.
  /// @param on_dismissed Optional callback invoked on the UI thread after the animation and successful dismissal.
  /// @throws std::logic_error If an active context is used from outside its owning UI thread.
  void Dismiss(std::function<void()> on_dismissed = {}) const;

private:
  GlassPopoverContext(LayerId id, std::function<void(std::function<void()>)> dismiss);

  LayerId id_;
  std::function<void(std::function<void()>)> dismiss_;

  friend struct GlassPopoverAccess;
};

/// @brief Builds custom popover content in the popup's composition scope.
///
/// The factory receives the popup's context. Return the View hierarchy to present inside the glass surface.
using GlassPopoverFactory = std::function<View(GlassPopoverContext)>;

/// @brief Creates a glass popup factory around arbitrary View content.
///
/// Present the returned factory with PopupHandle::Show(). The content can request animated dismissal through
/// GlassPopoverContext. Use ShowGlassPopover() to animate outside presses and cancellation as well.
/// @param content Nonempty factory that builds the View to present.
/// @return A popup factory that applies the glass surface and presentation animations.
/// @throws std::invalid_argument If content is empty.
PopupFactory GlassPopover(GlassPopoverFactory content);

/// @brief Tracks the presentation bounds of the trigger for a glass popover or menu.
///
/// Create with UseGlassPopoverAnchor(), then bind to one trigger with View::With().
/// The trigger must be mounted in the same window as the popup when it is shown.
class GlassPopoverAnchor {
public:
  /// @brief Retained geometry tracking managed by HuxerUI.
  class Extension final : public NodeExtension {
  public:
    /// @brief Initializes geometry tracking for the mounted trigger.
    /// @param node View that owns the extension.
    /// @param anchor Anchor declaration attached to the trigger.
    Extension(ViewNode& node, const GlassPopoverAnchor& anchor);

    /// @brief Updates the retained destination for the trigger's presentation bounds.
    /// @param node View that owns the extension.
    /// @param anchor Current anchor declaration.
    void Update(ViewNode& node, const GlassPopoverAnchor& anchor);

    /// @brief Records the trigger's presentation bounds in window coordinates.
    /// @param node Mounted trigger whose geometry was resolved for the current frame.
    /// @param measurer Text measurer supplied by the framework for this geometry callback.
    /// @return PaintInvalidation::None. Tracking updates the anchor geometry only.
    PaintInvalidation PrepareGeometry(ViewNode& node, TextMeasurer& measurer) override;

  private:
    std::shared_ptr<Rect> bounds_;
  };

  /// @brief Binds the trigger handle to the current View.
  /// @param context Modifier configuration for the trigger.
  void Configure(ModifierContext& context) const;

  bool operator==(const GlassPopoverAnchor& other) const = default;

private:
  GlassPopoverAnchor(ViewHandle target, std::shared_ptr<Rect> bounds);

  ViewHandle target_;
  std::shared_ptr<Rect> bounds_;

  friend GlassPopoverAnchor UseGlassPopoverAnchor();
  friend View GlassSelect(StringVariant, std::vector<StringVariant>, std::size_t, std::function<void(std::size_t)>);
  friend LayerId ShowGlassPopover(const PopupHandle&, const GlassPopoverAnchor&, GlassPopoverFactory, PopupOptions);
  friend LayerId ShowGlassMenu(const PopupHandle&, const GlassPopoverAnchor&, std::vector<GlassMenuItem>, PopupOptions);
};

/// @brief Retains an anchor for a glass popover or menu in the active window composition.
///
/// Attach the returned modifier to the trigger with View::With(). Pass it to ShowGlassPopover() or ShowGlassMenu()
/// while the trigger is mounted in the same window.
/// @return A modifier that tracks the trigger's presentation bounds.
/// @throws std::logic_error If there is no active window composition.
GlassPopoverAnchor UseGlassPopoverAnchor();

/// @brief Shows a glass popover positioned relative to a mounted View.
///
/// Entry and dismissal use a scale animation and honor reduced motion. When enabled, outside presses and cancel
/// requests start animated dismissal. Set PopupOptions::on_dismiss_request to handle those requests yourself.
/// @param popup Popup presenter for the window that owns the anchor.
/// @param anchor Handle bound to the mounted View that positions the popover.
/// @param content Nonempty factory that builds the View to present.
/// @param options Popup placement, focus, and dismissal policy. The default traps focus.
/// @return Identifier of the presented popup layer.
/// @throws std::invalid_argument If content is empty or placement values are invalid.
/// @throws std::logic_error If the anchor is unavailable or belongs to another window, or the call is off the UI thread.
LayerId ShowGlassPopover(
    const PopupHandle& popup,
    const ViewHandle& anchor,
    GlassPopoverFactory content,
    PopupOptions options = {.trap_focus = true}
);

/// @brief Shows a glass popover that grows from and retracts toward the mounted trigger.
///
/// Uses the same placement, dismissal policy, and reduced-motion handling as the ViewHandle overload.
/// @param popup Popup presenter for the window that owns the trigger.
/// @param anchor Anchor created with UseGlassPopoverAnchor() and attached to the mounted trigger.
/// @param content Nonempty factory that builds the View to present.
/// @param options Popup placement, focus, and dismissal policy. The default traps focus.
/// @return Identifier of the presented popup layer.
/// @throws std::invalid_argument If content is empty or placement values are invalid.
/// @throws std::logic_error If the trigger is unavailable or belongs to another window, or the call is off the UI thread.
LayerId ShowGlassPopover(
    const PopupHandle& popup,
    const GlassPopoverAnchor& anchor,
    GlassPopoverFactory content,
    PopupOptions options = {.trap_focus = true}
);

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
/// @param anchor Anchor created with UseGlassPopoverAnchor() and attached to the mounted trigger.
/// @param items Nonempty list of actions in display order.
/// @param options Popup placement, focus, and dismissal policy. The default traps focus.
/// @return Identifier of the presented popup layer.
/// @throws std::invalid_argument If items is empty, an enabled item has no callback, or placement values are invalid.
/// @throws std::logic_error If the trigger is unavailable or belongs to another window, or the call is off the UI thread.
LayerId ShowGlassMenu(
    const PopupHandle& popup,
    const GlassPopoverAnchor& anchor,
    std::vector<GlassMenuItem> items,
    PopupOptions options = {.trap_focus = true}
);

} // namespace huxerui::liquidglass
