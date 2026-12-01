#include <huxerui/liquidglass.h>

#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>

namespace huxerui::liquidglass {
namespace {

constexpr std::string_view shader_body = R"(
LG_VEC3 lg_corner_edge(LG_VEC3 edge, LG_VEC2 position, LG_VEC2 direction, float radius) {
  LG_VEC2 delta = LG_VEC2(radius, radius) - position;
  if (delta.x <= 0.0 || delta.y <= 0.0) return edge;
  float distance_to_center = length(delta);
  float distance_to_edge = radius - distance_to_center;
  if (distance_to_edge >= edge.x) return edge;
  return LG_VEC3(distance_to_edge, direction * (delta / max(distance_to_center, 0.0001)));
}

LG_VEC3 lg_nearest_edge(HuxerUIBackdropInput data) {
  LG_VEC2 p = data.position;
  LG_VEC2 remaining = data.size - p;
  LG_VEC3 edge = LG_VEC3(p.x, 1.0, 0.0);
  if (p.y < edge.x) edge = LG_VEC3(p.y, 0.0, 1.0);
  if (remaining.x < edge.x) edge = LG_VEC3(remaining.x, -1.0, 0.0);
  if (remaining.y < edge.x) edge = LG_VEC3(remaining.y, 0.0, -1.0);
  edge = lg_corner_edge(edge, p, LG_VEC2(1.0, 1.0), data.corner_radii.x);
  edge = lg_corner_edge(edge, LG_VEC2(remaining.x, p.y), LG_VEC2(-1.0, 1.0), data.corner_radii.y);
  edge = lg_corner_edge(edge, remaining, LG_VEC2(-1.0, -1.0), data.corner_radii.z);
  return lg_corner_edge(edge, LG_VEC2(p.x, remaining.y), LG_VEC2(1.0, -1.0), data.corner_radii.w);
}

LG_VEC4 huxerui_backdrop(HuxerUIBackdropInput data) {
  float edge_width = min(huxerui_parameter(data, 1), 0.5 * min(data.size.x, data.size.y));
  LG_VEC3 edge = lg_nearest_edge(data);
  if (edge.x >= edge_width || edge_width <= 0.0) return huxerui_sample_blurred_backdrop(data, data.position);

  float rim = 1.0 - smoothstep(0.0, edge_width, edge.x);
  LG_VEC2 displacement = edge.yz * rim;
  LG_VEC2 position = data.position + displacement * huxerui_parameter(data, 0);
  LG_VEC4 soft = huxerui_sample_blurred_backdrop(data, position);
  LG_VEC4 sharp = huxerui_sample_backdrop(data, position);
  LG_VEC4 color = soft + (sharp - soft) * (0.54 * rim);
  float dispersion = huxerui_parameter(data, 2);
  if (dispersion > 0.0) {
    LG_VEC4 red = huxerui_sample_blurred_backdrop(data, position + displacement * dispersion);
    LG_VEC4 blue = huxerui_sample_blurred_backdrop(data, position - displacement * dispersion);
    // Re-premultiply each channel with the central tap's coverage.
    if (red.a > 0.0001) color.r = min(red.r / red.a, 1.0) * color.a;
    if (blue.a > 0.0001) color.b = min(blue.b / blue.a, 1.0) * color.a;
  }
  float light = dot(edge.yz, LG_VEC2(0.6, 0.8));
  float bevel = 1.0 - smoothstep(0.3, max(0.4, min(edge_width, 2.3)), edge.x);
  float strength = huxerui_parameter(data, 3);
  color.rgb *= 1.0 - 0.27 * strength * rim * max(-light, 0.0);
  float reflection = strength * (0.28 * rim * rim + 0.72 * bevel) * (0.30 + 0.70 * max(light, 0.0));
  color.rgb += (LG_VEC3(color.a, color.a, color.a) - color.rgb) * reflection;
  return color;
}
)";

const BackdropShader& GlassShader() {
  static const auto shader = [] {
    using Language = BackdropShader::Language;
    constexpr std::string_view glsl_types = "\n#define LG_VEC2 vec2\n#define LG_VEC3 vec3\n#define LG_VEC4 vec4\n";
    constexpr std::string_view hlsl_and_metal_types =
        "\n#define LG_VEC2 float2\n#define LG_VEC3 float3\n#define LG_VEC4 float4\n";
    const auto glsl = std::string(glsl_types).append(shader_body);
    const auto hlsl_and_metal = std::string(hlsl_and_metal_types).append(shader_body);
    return BackdropShader::FromSources(std::array{
        BackdropShader::Source{Language::GlslEs100, glsl},
        BackdropShader::Source{Language::GlslEs300, glsl},
        BackdropShader::Source{Language::Glsl, glsl},
        BackdropShader::Source{Language::Hlsl, hlsl_and_metal},
        BackdropShader::Source{Language::Metal, hlsl_and_metal},
    }, 4);
  }();
  return shader;
}

} // namespace

BackdropFilter MakeFilter(Options options) {
  for (const float value : {options.blur_sigma, options.refraction, options.edge_width, options.dispersion,
                           options.highlight}) {
    if (!std::isfinite(value) || value < 0.0F) {
      throw std::invalid_argument("HuxerUI LiquidGlass options must be finite and non-negative");
    }
  }
  if (options.highlight > 1.0F) {
    throw std::invalid_argument("HuxerUI LiquidGlass highlight must be between zero and one");
  }

  const bool has_rim = options.edge_width > 0.0F &&
      (options.refraction > 0.0F || options.dispersion > 0.0F || options.highlight > 0.0F);
  const float outsets = has_rim ? options.refraction + options.dispersion : 0.0F;
  if (!std::isfinite(outsets + 3.0F * options.blur_sigma)) {
    throw std::invalid_argument("HuxerUI LiquidGlass sampling range must be finite");
  }
  if (!has_rim) return BackdropFilter::GaussianBlur(options.blur_sigma);

  const std::array parameters{options.refraction, options.edge_width, options.dispersion, options.highlight};
  return BackdropFilter::FromShader(
      GlassShader(), parameters, {.outsets = EdgeInsets::All(outsets), .blur_sigma = options.blur_sigma}
  );
}

GlassStyle GlassStyle::Default() {
  return {};
}

GlassStyle GlassStyle::Light() {
  return {
      .tint = Color::Rgb(245, 249, 255, 0.76F),
      .solid_fill = Color::Rgb(245, 249, 255),
      .foreground = Color::Rgb(23, 34, 56),
      .border = Color::Rgb(39, 62, 104, 0.28F),
      .focus = Color::Rgb(22, 65, 155),
      .hover = Color::Rgb(31, 64, 120, 0.12F),
      .tab_bar_fill = Color::Rgb(14, 20, 36, 0.84F),
  };
}

GlassStyle GlassStyle::HighContrast() {
  return {
      .backdrop = GlassBackdropMode::Solid,
      .tint = Color::Black(),
      .solid_fill = Color::Black(),
      .border = Color::White(),
      .focus = Color::Rgb(255, 223, 99),
      .hover = Color::Rgb(255, 255, 255, 0.23F),
      .tab_bar_fill = Color::Black(),
  };
}

void GlassSurface::Configure(ModifierContext& context) const {
  const auto& style = context.GetEnvironment<GlassStyle>();
  auto fill = use_theme_tint ? style.tint : tint;
  switch (style.backdrop) {
  case GlassBackdropMode::Refraction:
    context.Apply(Backdrop(MakeFilter(optics)));
    break;
  case GlassBackdropMode::Blur:
    if (optics.blur_sigma != 0.0F) context.Apply(Backdrop(BackdropFilter::GaussianBlur(optics.blur_sigma)));
    break;
  case GlassBackdropMode::Solid:
    if (use_theme_tint) fill = style.solid_fill;
    fill.alpha = 1.0F;
    break;
  }
  context.Apply(Background(fill), Border{.color = style.border});
}

} // namespace huxerui::liquidglass
