#include "ElementBackgroundBorder.h"
#include "../../Include/RmlUi/Core/Box.h"
#include "../../Include/RmlUi/Core/ComputedValues.h"
#include "../../Include/RmlUi/Core/Context.h"
#include "../../Include/RmlUi/Core/DecorationTypes.h"
#include "../../Include/RmlUi/Core/Element.h"
#include "../../Include/RmlUi/Core/MeshUtilities.h"
#include "../../Include/RmlUi/Core/Profiling.h"
#include "../../Include/RmlUi/Core/RenderManager.h"
#include "ElementStyle.h"

namespace Rml {

ElementBackgroundBorder::ElementBackgroundBorder() {}

void ElementBackgroundBorder::Render(Element* element)
{
	if (background_dirty || border_dirty)
	{
		for (auto& background : backgrounds)
		{
			if (background.first != BackgroundType::BackgroundBorder)
				background.second.geometry.Release();
		}

		GenerateGeometry(element);

		background_dirty = false;
		border_dirty = false;
	}

	if (Background* background = GetBackground(BackgroundType::BackgroundBorder))
	{
		const Vector2f offset = element->GetAbsoluteOffset(BoxArea::Border);
		RenderShadows(offset, false);
		background->geometry.Render(offset);
		RenderShadows(offset, true);
	}
}

void ElementBackgroundBorder::RenderShadows(Vector2f offset, bool above)
{
	for (const Shadow& shadow : shadows)
	{
		if (shadow.above == above)
			shadow.geometry.Render(offset, {}, shadow.shader);
	}
}

static CornerSizes FitCorners(CornerSizes corners, Vector2f size)
{
	float scale = 1.f;
	const auto Limit = [&scale](float room, float wanted) {
		if (wanted > room && wanted > 0.f)
			scale = Math::Min(scale, room / wanted);
	};
	Limit(size.x, corners[0] + corners[1]);
	Limit(size.y, corners[1] + corners[2]);
	Limit(size.x, corners[2] + corners[3]);
	Limit(size.y, corners[3] + corners[0]);
	for (float& corner : corners)
		corner *= scale;
	return corners;
}

static float SpreadCorner(float corner, float spread, bool inset)
{
	if (inset)
		return Math::Max(corner - spread, 0.f);
	if (corner >= spread)
		return Math::Max(corner + spread, 0.f);
	const float missing = 1.f - corner / spread;
	return corner + spread * (1.f - missing * missing * missing);
}

static Vector4f ToVector(const CornerSizes& corners)
{
	return {corners[0], corners[1], corners[2], corners[3]};
}

static Vector4f ToVector(Vector2f position, Vector2f size)
{
	const Vector2f half = size * 0.5f;
	return {position.x + half.x, position.y + half.y, half.x, half.y};
}

static CornerSizes GrowCorners(CornerSizes corners, float grown)
{
	for (float& corner : corners)
		corner = (corner > 0.f ? Math::Max(corner + grown, 0.f) : 0.f);
	return corners;
}

static ColourbPremultiplied Faded(ColourbPremultiplied color, float opacity)
{
	for (byte* channel : {&color.red, &color.green, &color.blue, &color.alpha})
		*channel = byte(float(*channel) * opacity);
	return color;
}

void ElementBackgroundBorder::AddShadow(RenderManager& render_manager, const Mesh& mesh, const Dictionary& parameters, bool above)
{
	Shadow shadow;
	shadow.above = above;
	shadow.geometry = render_manager.MakeGeometry(Mesh(mesh));
	shadow.shader = render_manager.CompileShader("box-shadow", parameters);
	shadows.push_back(std::move(shadow));
}

void ElementBackgroundBorder::GenerateShadows(Element* element, RenderManager& render_manager, float opacity)
{
	const Property* property = element->GetStyle()->GetLocalPropertyWithResolvedVariables(PropertyId::BoxShadow);
	const BoxShadowList list =
		(property && property->value.GetType() == Variant::BOXSHADOWLIST ? property->value.GetReference<BoxShadowList>() : BoxShadowList{});

	const auto GetLength = [element](PropertyId id) {
		const Property* length = element->GetStyle()->GetLocalPropertyWithResolvedVariables(id);
		return length ? element->ResolveLength(length->GetNumericValue()) : 0.f;
	};
	const float outline_width = GetLength(PropertyId::OutlineWidth);
	const float outline_offset = GetLength(PropertyId::OutlineOffset);

	for (int i = 0; i < element->GetNumBoxes(); i++)
	{
		const RenderBox outer = element->GetRenderBox(BoxArea::Border, i);
		const CornerSizes outer_corners = FitCorners(outer.GetBorderRadius(), outer.GetFillSize());

		for (auto it = list.rbegin(); it != list.rend(); ++it)
		{
			const bool inset = it->inset;
			const float sigma = 0.5f * element->ResolveLength(it->blur_radius);
			const float spread = element->ResolveLength(it->spread_distance);
			const Vector2f shift = {element->ResolveLength(it->offset_x), element->ResolveLength(it->offset_y)};

			const RenderBox edge = inset ? element->GetRenderBox(BoxArea::Padding, i) : outer;
			const EdgeSizes widths = edge.GetBorderWidths();
			const Vector2f edge_position = edge.GetBorderOffset() + edge.GetFillOffset();
			const Vector2f edge_size = edge.GetFillSize();

			CornerSizes edge_corners = outer_corners;
			for (size_t corner = 0; corner < 4; corner++)
				edge_corners[corner] = Math::Max(edge_corners[corner] - Math::Max(widths[corner], widths[(corner + 3) % 4]), 0.f);

			const float grown = inset ? -spread : spread;
			const Vector2f box_position = edge_position + shift - Vector2f(grown);
			const Vector2f box_size = Math::Max(edge_size + Vector2f(2.f * grown), Vector2f(0.f));
			CornerSizes box_corners;
			for (size_t corner = 0; corner < 4; corner++)
				box_corners[corner] = SpreadCorner(edge_corners[corner], spread, inset);
			box_corners = FitCorners(box_corners, box_size);

			const float reach = Math::RoundUp(3.f * sigma) + 1.f;
			const Vector2f quad_position = inset ? edge_position : box_position - Vector2f(reach);
			const Vector2f quad_size = inset ? edge_size : box_size + Vector2f(2.f * reach);

			Mesh mesh;
			MeshUtilities::GenerateQuad(mesh, quad_position, quad_size, Faded(it->color, opacity), quad_position, quad_position + quad_size);
			AddShadow(render_manager, mesh,
				{
					{"box", Variant(ToVector(box_position, box_size))},
					{"corners", Variant(ToVector(box_corners))},
					{"edge", Variant(ToVector(edge_position, edge_size))},
					{"edge_corners", Variant(ToVector(edge_corners))},
					{"sigma", Variant(sigma)},
					{"inset", Variant(inset)},
				},
				inset);
		}

		if (outline_width > 0.f)
		{
			const Property* color = element->GetStyle()->GetLocalPropertyWithResolvedVariables(PropertyId::OutlineColor);
			const Vector2f hole_position = outer.GetBorderOffset() - Vector2f(outline_offset);
			const Vector2f hole_size = Math::Max(outer.GetFillSize() + Vector2f(2.f * outline_offset), Vector2f(0.f));
			const Vector2f ring_position = hole_position - Vector2f(outline_width);
			const Vector2f ring_size = hole_size + Vector2f(2.f * outline_width);

			Mesh mesh;
			MeshUtilities::GenerateQuad(mesh, ring_position - Vector2f(1.f), ring_size + Vector2f(2.f),
				Faded((color ? color->Get<Colourb>() : Colourb()).ToPremultiplied(), opacity), ring_position - Vector2f(1.f),
				ring_position + ring_size + Vector2f(1.f));
			AddShadow(render_manager, mesh,
				{
					{"box", Variant(ToVector(ring_position, ring_size))},
					{"corners", Variant(ToVector(GrowCorners(outer_corners, outline_offset + outline_width)))},
					{"edge", Variant(ToVector(hole_position, hole_size))},
					{"edge_corners", Variant(ToVector(GrowCorners(outer_corners, outline_offset)))},
				},
				true);
		}
	}
}

void ElementBackgroundBorder::DirtyBackground()
{
	background_dirty = true;
}

void ElementBackgroundBorder::DirtyBorder()
{
	border_dirty = true;
}

Geometry* ElementBackgroundBorder::GetClipGeometry(Element* element, BoxArea clip_area)
{
	BackgroundType type = {};
	switch (clip_area)
	{
	case Rml::BoxArea::Border: type = BackgroundType::ClipBorder; break;
	case Rml::BoxArea::Padding: type = BackgroundType::ClipPadding; break;
	case Rml::BoxArea::Content: type = BackgroundType::ClipContent; break;
	default: RMLUI_ERROR; return nullptr;
	}

	RenderManager* render_manager = element->GetRenderManager();
	Geometry& geometry = GetOrCreateBackground(type).geometry;
	if (render_manager && !geometry)
	{
		Mesh mesh = geometry.Release(Geometry::ReleaseMode::ClearMesh);
		MeshUtilities::GenerateBackground(mesh, element->GetRenderBox(clip_area), ColourbPremultiplied(255));
		geometry = render_manager->MakeGeometry(std::move(mesh));
	}

	return &geometry;
}

ElementBackgroundBorder::Background* ElementBackgroundBorder::GetBackground(BackgroundType type)
{
	auto it = backgrounds.find(type);
	if (it != backgrounds.end())
		return &it->second;
	return nullptr;
}

ElementBackgroundBorder::Background& ElementBackgroundBorder::GetOrCreateBackground(BackgroundType type)
{
	auto it = backgrounds.find(type);
	if (it != backgrounds.end())
		return it->second;

	Background& background = backgrounds[type];
	return background;
}

void ElementBackgroundBorder::EraseBackground(BackgroundType type)
{
	backgrounds.erase(type);
}

void ElementBackgroundBorder::GenerateGeometry(Element* element)
{
	RMLUI_ZoneScoped;
	RenderManager* render_manager = element->GetRenderManager();
	if (!render_manager)
		return;

	const ComputedValues& computed = element->GetComputedValues();
	const float opacity = computed.opacity();
	shadows.clear();
	if (computed.has_box_shadow() || element->GetLocalProperty(PropertyId::OutlineWidth))
		GenerateShadows(element, *render_manager, opacity);

	ColourbPremultiplied background_color = computed.background_color().ToPremultiplied(opacity);
	Array<ColourbPremultiplied, 4> border_colors = {
		computed.border_top_color().ToPremultiplied(opacity),
		computed.border_right_color().ToPremultiplied(opacity),
		computed.border_bottom_color().ToPremultiplied(opacity),
		computed.border_left_color().ToPremultiplied(opacity),
	};

	Geometry& geometry = GetOrCreateBackground(BackgroundType::BackgroundBorder).geometry;
	Mesh mesh = geometry.Release(Geometry::ReleaseMode::ClearMesh);

	for (int i = 0; i < element->GetNumBoxes(); i++)
		MeshUtilities::GenerateBackgroundBorder(mesh, element->GetRenderBox(BoxArea::Padding, i), background_color, border_colors.data());

	geometry = render_manager->MakeGeometry(std::move(mesh));
}

} // namespace Rml
