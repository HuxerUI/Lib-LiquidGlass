# Lib-LiquidGlass

Lib-LiquidGlass brings real-time liquid glass materials and interactive controls to HuxerUI. Its glass surfaces refract the content behind them, combining blur, chromatic dispersion, and a directional rim highlight. Use the built-in controls or apply the material and press feedback to your own views.

## Showcase

![The glass lens follows a drag from Aurora to Tide and back to Dusk before the scene changes on release](docs/showcase/glass-controls.webp)

Press and hold the active tab in the [preview app](examples/preview), then drag across the bottom bar. The glass lens follows your pointer as you reverse direction. Release over **Dusk** or **Tide** to switch scenes.

Drag **Ribbon intensity** to adjust the background, or open **Preview filters** to compare refraction, blur, and solid fills.

## Integration

After declaring your application target, add `HuxerUI::LiquidGlass` with one of the following CMake calls. Replace `your_app` with your target name. Use either `TAG` or `COMMIT` for the Git dependency.

**Pin to a release tag.** Replace `<release-tag>` with a Git tag from this repository.

```cmake
huxerui_use_library(your_app
        TARGET HuxerUI::LiquidGlass
        URL "https://github.com/HuxerUI/Lib-LiquidGlass.git"
        TAG "<release-tag>"
)
```

**Pin to an exact commit.** Replace `<full-commit-sha>` with the full 40-character commit SHA.

```cmake
huxerui_use_library(your_app
        TARGET HuxerUI::LiquidGlass
        URL "https://github.com/HuxerUI/Lib-LiquidGlass.git"
        COMMIT "<full-commit-sha>"
)
```

Include `<huxerui/liquidglass.h>` from C++20 sources, or use `import LiquidGlass;` in an mcpp project that has added the library as a dependency. The API is in `huxerui::liquidglass`.

## Quick start

Use `GlassButton` for actions and keep switch, slider, and tab values in application state. Each control requests a change through its callback. Pass the accepted value back on recomposition.

```cpp
#include <huxerui/huxerui.h>
#include <huxerui/liquidglass.h>

using namespace huxerui;
namespace glass = huxerui::liquidglass;

[[huxerui::composable]]
View VolumeControls() {
  auto muted = UseState(false);
  auto volume = UseState(0.5F);

  return Column {
    Text("Volume", TextRole::Label).With(Semantics{.hidden = true}),
    glass::GlassSlider("Volume", volume, [volume](float next) { volume = next; }).With(Enabled(!muted)),
    glass::GlassSwitch("Mute", muted, [muted](bool next) { muted = next; }),
    glass::GlassButton("Reset volume").OnClick([volume] { volume = 0.5F; }),
  }.With(Spacing(12.0F), CrossAlign(CrossAxisAlignment::Stretch));
}
```

- Use `GlassCheckbox(label, checked, on_changed)` for independently selectable options such as preview filters.
- Use `GlassSegmentedButton(labels, selected, on_changed)` for mutually exclusive settings such as a filter mode.
- Use `GlassSelect(label, options, selected, on_changed)` for a single choice from an anchored glass dropdown.
- Use `GlassTabBar` for navigation with a draggable glass indicator.

Use `GlassTextField` for single-line input. Keep the complete editing value in application state so cursor moves,
selections, and input method composition survive recomposition.
Use `GlassTextFieldOptions` to pass the validation result and handle keyboard submission.

```cpp
auto note = UseState(TextEditingValue{});
auto validation = UseState(ValidationResult{});
return glass::GlassTextField("Scene note", note, [note](const TextEditingValue& next) { note = next; }, {
    .validation = validation,
    .on_submitted = [note, validation] { validation = Required("Enter a scene note.")(note->text); },
});
```

## Toolbars and popovers

Put glass actions in `GlassToolbar` to share one backdrop. Each `GlassIconButton` takes an accessible label and uses
the standard `OnClick()` binding. A standalone glass action draws its own surface.

```cpp
[[huxerui::composable]]
View SceneToolbar(ImageVariant next_icon, ImageVariant filters_icon, std::function<void()> next_scene) {
  auto popup = UsePopup();
  auto anchor = glass::UseGlassPopoverAnchor();
  auto show_filters = [popup, anchor] {
    glass::ShowGlassPopover(popup, anchor, [](glass::GlassPopoverContext context) {
      return Column {
        Text("Scene filters").With(InheritForeground{}),
        glass::GlassButton("Done").OnClick([context] { context.Dismiss(); }),
      }.With(Padding(12.0F), Spacing(8.0F));
    });
  };
  return glass::GlassToolbar({
    glass::GlassIconButton(next_icon, "Next scene").OnClick(std::move(next_scene)),
    glass::GlassIconButton(filters_icon, "Scene filters").OnClick(show_filters).With(anchor),
  });
}
```

`ShowGlassPopover()` traps focus by default and animates dismissal on outside presses and cancel requests.
Pass an optional callback to `context.Dismiss()` to run an action after successful dismissal.
`ShowGlassMenu()` takes the same anchor type and adds arrow-key navigation for menu items.

## Dialogs and bottom sheets

Use `GlassDialog()` with the SDK's modal dialog presenter when an action needs confirmation. Its actions share one
glass surface. To use the glass transition, set the following override in the theme that encloses the presenter.

```cpp
auto dialog_style = UseEnvironment<DialogStyle>();
dialog_style.motion = glass::GlassDialogMotion();
definition.Set(dialog_style);
```

Capture the presenter under that theme with `UseDialog()`. The transition follows the SDK's reduced-motion setting.
Use `GlassDialogConfirmRole::Destructive` to identify an irreversible confirmation with the theme's error accent.

```cpp
auto dialogs = UseDialog();
return glass::GlassButton("Clear note").OnClick([dialogs, clear_note] {
  dialogs.Show(glass::GlassDialog("Clear scene note?", "This clears the note for this scene.",
                                "Clear note", "Cancel", clear_note, glass::GlassDialogConfirmRole::Destructive));
});
```

Use `GlassBottomSheet()` to present scrollable content above the bottom safe area. Set the sheet appearance
in the surrounding theme. Drag the handle downward to dismiss the sheet.

```cpp
definition.Set(glass::GlassBottomSheetStyle(UseEnvironment<glass::GlassStyle>(), UseEnvironment<BottomSheetStyle>()));
```

Capture the presenter under that theme with `UseBottomSheet()`.

```cpp
auto sheets = UseBottomSheet();
return glass::GlassButton("Scene details").OnClick([sheets] {
  sheets.Show(glass::GlassBottomSheet([](BottomSheetContext sheet) {
    return Column {
      Text("Scene details", TextRole::Title).With(InheritForeground{}),
      Text("A soft aurora over a quiet horizon.").With(InheritForeground{}),
      Button("Done").OnClick([sheet] { sheet.Dismiss(); }),
    }.With(Spacing(12.0F), CrossAlign(CrossAxisAlignment::Stretch));
  }));
});
```

Set `GlassStyle` with `ThemeDefinition::Set()` to style actions, toolbars, and popovers together. The dark default,
`GlassStyle::Light()`, and `GlassStyle::HighContrast()` are starting points. `GlassBackdropMode::Blur` uses only
Gaussian blur, and `GlassBackdropMode::Solid` draws an opaque fill without sampling the backdrop. Switch and slider
thumbs and the tab selection indicator follow the same mode. Reduced motion is controlled separately by the HuxerUI theme.
Set `GlassStyle::selected_fill` to tint checked boxes and selected segments. Set `GlassStyle::focus` to change their keyboard focus outline.
Set `GlassStyle::error` for invalid text fields and destructive dialog action labels.

## Custom glass effects

Use `GlassSurface` for the material and `GlassPress` for the press highlight and spring scale. `GlassPress` replaces the control's indication. The control still handles activation through `OnClick()`.

```cpp
View DetailsButton(State<bool> show_details) {
  return Button("Show details")
      .OnClick([show_details] { show_details = true; })
      .With(glass::GlassSurface{}, glass::GlassPress{}, CornerRadius(16.0F));
}
```

Set `GlassSurface{.use_theme_tint = true}` for a custom surface that inherits the current tint and solid fill.
An explicitly tinted surface uses its own color and inherits the backdrop mode and border.

Use `MakeFilter()` when you need to draw the effect in a specific region. Place the Canvas above the content you want to sample. Pass the destination rectangle and corner radii to `DrawBackdrop()`.

```cpp
View GlassLens() {
  static const auto filter = glass::MakeFilter({.blur_sigma = 5.0F, .refraction = 10.0F});
  return Canvas([](PaintContext& paint, Size size) {
    paint.DrawBackdrop({0.0F, 0.0F, size.width, size.height}, filter, CornerRadii{16.0F});
  }).With(Frame{.width = 240.0F, .height = 120.0F});
}
```

To use a View's bounds as the destination, apply `Backdrop(glass::MakeFilter())` with `View::With()`. Set `CornerRadius` to round the filtered area.

See the [public header](include/huxerui/liquidglass.h) for optical options, input behavior, and callback contracts.

## Platform support

The material and controls use HuxerUI rendering and input on Android, iOS, macOS, Windows, Linux, and Web. Refraction requires a shader-capable renderer and a readable backdrop. Filters sample content already drawn in the same rendering slice. A separate `PlatformView` can form a sampling boundary. When the shader cannot run, HuxerUI can fall back to Gaussian blur or preserve the original backdrop. Glass tint and borders are drawn independently of refraction.

## Run the preview

From the library root, run the preview. Replace `macos` with your target platform.

```sh
huxerui run macos
```

The [preview](examples/preview/src/app.cpp) includes a shared toolbar, an animated menu, and a custom filters popover.
The scene selector and tabs control the same selection.
Use Filters to switch the light background, backdrop mode, or ribbon visibility. The slider, draggable tabs, and
independent reduced-motion switch are available on the main screen.

## License

[MIT](LICENSE)
