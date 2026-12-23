#include "ImageLayer.h"
#include "../../Include/RmlUi/Core/Element.h"
#include "../../Include/RmlUi/Core/ElementUtilities.h"
#include "../../Include/RmlUi/Core/Math.h"
#include "../../Include/RmlUi/Core/MeshUtilities.h"
#include "../../Include/RmlUi/Core/StringUtilities.h"
#include "Calculation.h"
#include "ValueList.h"
#include <algorithm>
#include <stdlib.h>

namespace Rml {

static constexpr int MAX_TILES = 10000;

Vector2f ImageLayer::ResolveSize(Element* element, Vector2f natural_size) const
{
	const Vector2f area = element->GetRenderBox(origin_area).GetFillSize();
	const bool has_natural_size = (natural_size.x > 0.f && natural_size.y > 0.f);
	const StringList words = SplitWords(size);
	const String first = (words.empty() ? "auto" : words[0]);
	const String second = (words.size() < 2 ? "auto" : words[1]);

	if (first == "cover" || first == "contain")
	{
		if (!has_natural_size)
			return area;
		const Vector2f ratio = area / natural_size;
		return natural_size * (first == "cover" ? Math::Max(ratio.x, ratio.y) : Math::Min(ratio.x, ratio.y));
	}

	Vector2f result = (has_natural_size ? natural_size : area);
	const bool has_width = (first != "auto" && ResolveLengthPercentage(result.x, first, element, area.x));
	const bool has_height = (second != "auto" && ResolveLengthPercentage(result.y, second, element, area.y));
	if (has_natural_size && has_width && !has_height)
		result.y = result.x * natural_size.y / natural_size.x;
	if (has_natural_size && has_height && !has_width)
		result.x = result.y * natural_size.x / natural_size.y;
	return Math::Max(result, Vector2f(0.f));
}

Vector2f ResolveImagePosition(const String& position, Element* element, Vector2f free_space)
{
	const StringList words = SplitWords(position);

	const auto IsHorizontal = [](const String& word) { return word == "left" || word == "right"; };
	const auto IsVertical = [](const String& word) { return word == "top" || word == "bottom"; };
	const auto IsFarEdge = [](const String& word) { return word == "right" || word == "bottom"; };

	Vector2f result = free_space * 0.5f;
	bool is_set[2] = {};
	for (size_t i = 0; i < words.size(); i++)
	{
		const String& word = words[i];
		if (word == "center" && words.size() > 1)
		{
			is_set[is_set[0] ? 1 : 0] = true;
			continue;
		}
		if (word == "center")
			break;

		if (IsHorizontal(word) || IsVertical(word))
		{
			const int axis = (IsVertical(word) ? 1 : 0);
			// A centered value placed before the keyword belongs to the other axis.
			if (is_set[axis])
				is_set[1 - axis] = true;
			float offset = 0.f;
			if (words.size() > 2 && i + 1 < words.size() && ResolveLengthPercentage(offset, words[i + 1], element, free_space[axis]))
				i++;
			result[axis] = (IsFarEdge(word) ? free_space[axis] - offset : offset);
			is_set[axis] = true;
			continue;
		}

		const int axis = (is_set[0] ? 1 : 0);
		ResolveLengthPercentage(result[axis], word, element, free_space[axis]);
		is_set[axis] = true;
	}
	return result;
}

// Clips a convex polygon to a rectangle.
static void ClipPolygon(Vector<Vector2f>& polygon, Vector2f rectangle_min, Vector2f rectangle_max)
{
	Vector<Vector2f> clipped;
	for (int side = 0; side < 4; side++)
	{
		const int axis = side / 2;
		const bool is_min = (side % 2 == 0);
		const float limit = (is_min ? rectangle_min[axis] : rectangle_max[axis]);
		const auto IsInside = [&](Vector2f point) { return is_min ? point[axis] >= limit : point[axis] <= limit; };

		clipped.clear();
		for (size_t i = 0; i < polygon.size(); i++)
		{
			const Vector2f current = polygon[i];
			const Vector2f next = polygon[(i + 1) % polygon.size()];
			if (IsInside(current))
				clipped.push_back(current);
			if (IsInside(current) != IsInside(next))
				clipped.push_back(Math::Lerp((limit - current[axis]) / (next[axis] - current[axis]), current, next));
		}
		polygon.swap(clipped);
	}
}

static void AddPolygon(Mesh& mesh, const Vector<Vector2f>& polygon, Vector2f image_position, ColourbPremultiplied color)
{
	if (polygon.size() < 3)
		return;
	const int offset = (int)mesh.vertices.size();
	for (const Vector2f point : polygon)
	{
		Vertex vertex;
		vertex.position = point;
		vertex.colour = color;
		vertex.tex_coord = point - image_position;
		mesh.vertices.push_back(vertex);
	}
	for (int i = 1; i + 1 < (int)polygon.size(); i++)
		mesh.indices.insert(mesh.indices.end(), {offset, offset + i + 1, offset + i});
}

void ImageLayer::GenerateMesh(Mesh& mesh, Element* element, Vector2f image_size, bool wraps, ColourbPremultiplied color) const
{
	const RenderBox origin_box = element->GetRenderBox(origin_area);
	const RenderBox clip_box = element->GetRenderBox(clip_area);
	const Vector2f origin = origin_box.GetBorderOffset() + origin_box.GetFillOffset();
	const Vector2f clip_min = clip_box.GetBorderOffset() + clip_box.GetFillOffset();
	const Vector2f clip_max = clip_min + clip_box.GetFillSize();
	const Vector2f area = origin_box.GetFillSize();
	if (image_size.x <= 0.f || image_size.y <= 0.f || clip_min.x >= clip_max.x || clip_min.y >= clip_max.y)
		return;

	const StringList words = SplitWords(repeat);
	const String first = (words.empty() ? "repeat" : words[0]);
	const String modes[2] = {
		first == "repeat-x"       ? "repeat"
			: first == "repeat-y" ? "no-repeat"
								  : first,
		first == "repeat-y"       ? "repeat"
			: first == "repeat-x" ? "no-repeat"
			: words.size() > 1    ? words[1]
								  : first,
	};

	// Find the tiles along each axis.
	Vector2f position = origin + ResolveImagePosition(this->position, element, area - image_size);
	Vector2f step = image_size;
	int num_tiles[2] = {1, 1};
	Vector2f tile_size = image_size;
	for (int axis = 0; axis < 2; axis++)
	{
		if (modes[axis] == "no-repeat")
			continue;
		if (modes[axis] == "round")
		{
			tile_size[axis] = area[axis] / Math::Max(Math::Round(area[axis] / image_size[axis]), 1.f);
			step[axis] = tile_size[axis];
			position[axis] = origin[axis];
		}
		else if (modes[axis] == "space")
		{
			const float count = Math::RoundDown(area[axis] / image_size[axis]);
			if (count > 1.f)
			{
				step[axis] = (area[axis] - image_size[axis]) / (count - 1.f);
				position[axis] = origin[axis];
			}
		}
		position[axis] -= Math::RoundUp((position[axis] - clip_min[axis]) / step[axis]) * step[axis];
		num_tiles[axis] = Math::Max(Math::RoundUpToInteger((clip_max[axis] - position[axis]) / step[axis]), 1);
	}

	Mesh outline;
	MeshUtilities::GenerateBackground(outline, clip_box, ColourbPremultiplied());
	Vector<Vector2f> clip_polygon;
	for (const Vertex& vertex : outline.vertices)
		clip_polygon.push_back(vertex.position);

	if (wraps && step == tile_size)
	{
		const Vector2f covered = {tile_size.x * (float)num_tiles[0], tile_size.y * (float)num_tiles[1]};
		ClipPolygon(clip_polygon, position, position + covered);
		AddPolygon(mesh, clip_polygon, position, color);
	}
	else
	{
		num_tiles[0] = Math::Min(num_tiles[0], MAX_TILES);
		num_tiles[1] = Math::Min(num_tiles[1], MAX_TILES / num_tiles[0] + 1);
		for (int y = 0; y < num_tiles[1]; y++)
		{
			for (int x = 0; x < num_tiles[0]; x++)
			{
				const Vector2f tile = position + Vector2f{step.x * (float)x, step.y * (float)y};
				Vector<Vector2f> polygon = clip_polygon;
				ClipPolygon(polygon, tile, tile + tile_size);
				AddPolygon(mesh, polygon, tile, color);
			}
		}
	}

	if (tile_size != image_size)
	{
		for (Vertex& vertex : mesh.vertices)
			vertex.tex_coord = vertex.tex_coord * image_size / tile_size;
	}
}

bool BorderImage::Parse(const String& value)
{
	StringList parts;
	StringUtilities::ExpandString(parts, value, '/', '(', ')');
	for (size_t i = 0; i < parts.size(); i++)
	{
		for (const String& word : SplitWords(parts[i]))
		{
			if (word.find('(') != String::npos && word.compare(0, 4, "calc") != 0)
				source = word;
			else if (word == "fill")
				fill = true;
			else if (word == "stretch" || word == "repeat" || word == "round" || word == "space")
				repeats.push_back(word);
			else
				(i == 0 ? slices : i == 1 ? widths : outsets).push_back(word);
		}
	}
	return !source.empty();
}

// Resolves up to four values in the order of top, right, bottom, left, with plain numbers as multiples of the given units.
static EdgeSizes ResolveEdges(const StringList& words, Element* element, Vector2f relative_size, EdgeSizes number_units, EdgeSizes default_sizes)
{
	EdgeSizes result = default_sizes;
	if (words.empty())
		return result;
	for (size_t i = 0; i < 4; i++)
	{
		const size_t index = (i < words.size() ? i : i == 3 && words.size() > 1 ? 1 : words.size() == 3 ? 1 : 0);
		const String& word = words[index];
		if (word == "auto")
			continue;
		char* end = nullptr;
		const float number = strtof(word.c_str(), &end);
		if (*end == '\0')
			result[i] = number * number_units[i];
		else
			ResolveLengthPercentage(result[i], word, element, i % 2 == 0 ? relative_size.y : relative_size.x);
	}
	return result;
}

static EdgeSizes GetBorderImageOutset(const StringList& outsets, Element* element)
{
	const EdgeSizes border = element->GetRenderBox(BoxArea::Padding).GetBorderWidths();
	return ResolveEdges(outsets, element, {}, border, {});
}

Vector2f BorderImage::GetAreaSize(Element* element) const
{
	const EdgeSizes outset = GetBorderImageOutset(outsets, element);
	return element->GetRenderBox(BoxArea::Border).GetFillSize() + Vector2f(outset[1] + outset[3], outset[0] + outset[2]);
}

void BorderImage::GenerateMesh(Mesh& mesh, Element* element, Vector2f image_size, ColourbPremultiplied color) const
{
	const EdgeSizes border = element->GetRenderBox(BoxArea::Padding).GetBorderWidths();
	const EdgeSizes outset = GetBorderImageOutset(outsets, element);
	const Vector2f area_position = element->GetRenderBox(BoxArea::Border).GetBorderOffset() - Vector2f(outset[3], outset[0]);
	const Vector2f area_size = GetAreaSize(element);

	const EdgeSizes unit = {1.f, 1.f, 1.f, 1.f};
	const EdgeSizes slice = ResolveEdges(slices, element, image_size, unit, {image_size.y, image_size.x, image_size.y, image_size.x});
	const EdgeSizes width = ResolveEdges(widths, element, area_size, border, border);

	// The image and the area are both divided by four lines along each axis.
	const float image_lines[2][4] = {
		{0.f, Math::Min(slice[3], image_size.x), Math::Max(image_size.x - slice[1], 0.f), image_size.x},
		{0.f, Math::Min(slice[0], image_size.y), Math::Max(image_size.y - slice[2], 0.f), image_size.y},
	};
	const float area_lines[2][4] = {
		{0.f, width[3], area_size.x - width[1], area_size.x},
		{0.f, width[0], area_size.y - width[2], area_size.y},
	};

	const auto GetNumTiles = [&](int axis, float scale) {
		const String mode = (repeats.empty() ? "stretch" : repeats[Math::Min((size_t)axis, repeats.size() - 1)]);
		const float image_part = (image_lines[axis][2] - image_lines[axis][1]) * scale;
		if (mode == "stretch" || image_part <= 0.f)
			return 1;
		return Math::Clamp(Math::RoundToInteger((area_lines[axis][2] - area_lines[axis][1]) / image_part), 1, MAX_TILES);
	};

	for (int row = 0; row < 3; row++)
	{
		for (int column = 0; column < 3; column++)
		{
			const bool is_center = (row == 1 && column == 1);
			const Vector2f image_min = {image_lines[0][column], image_lines[1][row]};
			const Vector2f image_max = {image_lines[0][column + 1], image_lines[1][row + 1]};
			const Vector2f part_min = {area_lines[0][column], area_lines[1][row]};
			const Vector2f part_max = {area_lines[0][column + 1], area_lines[1][row + 1]};
			if ((is_center && !fill) || part_min.x >= part_max.x || part_min.y >= part_max.y || image_min.x > image_max.x ||
				image_min.y > image_max.y)
				continue;

			// The edges are scaled to the width of the border before they are repeated.
			const float scale_x = (row == 1 ? 1.f : (part_max.y - part_min.y) / Math::Max(image_max.y - image_min.y, 0.001f));
			const float scale_y = (column == 1 ? 1.f : (part_max.x - part_min.x) / Math::Max(image_max.x - image_min.x, 0.001f));
			const int num_columns = (column == 1 ? GetNumTiles(0, scale_x) : 1);
			const int num_rows = (row == 1 ? GetNumTiles(1, scale_y) : 1);
			const Vector2f tile_size = (part_max - part_min) / Vector2f((float)num_columns, (float)num_rows);
			for (int y = 0; y < num_rows; y++)
			{
				for (int x = 0; x < num_columns; x++)
				{
					const Vector2f tile_position = area_position + part_min + tile_size * Vector2f((float)x, (float)y);
					MeshUtilities::GenerateQuad(mesh, tile_position, tile_size, color, image_min, image_max);
				}
			}
		}
	}
}

} // namespace Rml
