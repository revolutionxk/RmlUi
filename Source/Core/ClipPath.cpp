#include "ClipPath.h"
#include "../../Include/RmlUi/Core/Element.h"
#include "../../Include/RmlUi/Core/Math.h"
#include "../../Include/RmlUi/Core/MeshUtilities.h"
#include "../../Include/RmlUi/Core/StringUtilities.h"
#include "Calculation.h"
#include "ElementStyle.h"
#include "ImageLayer.h"
#include "ValueList.h"
#include <algorithm>

namespace Rml {

static ClipPath::Polygon MakePolygon(const String& arguments, Element* element, Vector2f size)
{
	StringList points;
	StringUtilities::ExpandString(points, arguments, ',', '(', ')');
	ClipPath::Polygon polygon;
	for (const String& point : points)
	{
		const StringList words = SplitWords(point);
		if (words.size() == 1 && (words[0] == "nonzero" || words[0] == "evenodd"))
			continue;
		Vector2f position;
		if (words.size() != 2 || !ResolveLengthPercentage(position.x, words[0], element, size.x) ||
			!ResolveLengthPercentage(position.y, words[1], element, size.y))
			return {};
		polygon.push_back(position);
	}
	return polygon;
}

static ClipPath::Polygon MakeEllipse(const String& arguments, bool is_circle, Element* element, Vector2f size)
{
	const size_t at = arguments.find("at ");
	const StringList radii = SplitWords(arguments.substr(0, at));
	const Vector2f center = (at == String::npos ? size * 0.5f : ResolveImagePosition(arguments.substr(at + 3), element, size));

	const Vector2f nearest = Math::Min(center, size - center);
	const Vector2f farthest = Math::Max(center, size - center);
	const float diagonal = size.Magnitude() / Math::SquareRoot(2.f);
	Vector2f radius = nearest;
	for (size_t axis = 0; axis < 2 && !radii.empty(); axis++)
	{
		const String& word = radii[Math::Min(axis, radii.size() - 1)];
		if (word == "farthest-side")
			radius[axis] = farthest[axis];
		else if (word != "closest-side" && !ResolveLengthPercentage(radius[axis], word, element, is_circle ? diagonal : size[axis]))
			return {};
	}
	if (is_circle && (radii.empty() || radii[0] == "closest-side"))
		radius = Vector2f(Math::Min(radius.x, radius.y));
	else if (is_circle)
		radius = Vector2f(Math::Max(radius.x, radius.y));

	const int num_points = Math::Clamp(16 + Math::RoundToInteger(Math::Max(radius.x, radius.y) / 3.f), 16, 200);
	ClipPath::Polygon polygon;
	for (int i = 0; i < num_points; i++)
	{
		const float angle = 2.f * Math::RMLUI_PI * float(i) / float(num_points);
		polygon.push_back(center + Vector2f(Math::Cos(angle), Math::Sin(angle)) * radius);
	}
	return polygon;
}

static ClipPath::Polygon MakeInset(const String& arguments, Element* element, Vector2f size)
{
	const size_t round = arguments.find("round ");
	const auto ResolveSides = [&](const String& value, Array<float, 4>& sides, bool is_radius) {
		const StringList words = SplitWords(value.substr(0, value.find('/')));
		for (size_t i = 0; i < 4 && !words.empty(); i++)
		{
			const size_t index = (i < words.size() ? i : i == 3 && words.size() > 1 ? 1 : i == 2 ? 0 : words.size() > 1 ? 1 : 0);
			const float base = (is_radius ? Math::Min(size.x, size.y) : i % 2 == 0 ? size.y : size.x);
			if (!ResolveLengthPercentage(sides[i], words[index], element, base))
				return false;
		}
		return true;
	};

	Array<float, 4> sides = {};
	CornerSizes corners = {};
	if (!ResolveSides(arguments.substr(0, round), sides, false) ||
		(round != String::npos && !ResolveSides(arguments.substr(round + 6), corners, true)))
		return {};

	const Vector2f position = {sides[3], sides[0]};
	const Vector2f inner_size = Math::Max(size - Vector2f(sides[1] + sides[3], sides[0] + sides[2]), Vector2f(0.f));
	Mesh mesh;
	MeshUtilities::GenerateBackground(mesh, RenderBox(inner_size, position, {}, corners), ColourbPremultiplied(255));
	ClipPath::Polygon polygon;
	for (const Vertex& vertex : mesh.vertices)
		polygon.push_back(vertex.position);
	return polygon;
}

ClipPath::Polygon ClipPath::Resolve(Element* element)
{
	const String value = element->GetStyle()->GetLocalString(PropertyId::ClipPath);
	const size_t open = value.find('(');
	const size_t close = value.rfind(')');
	if (open == String::npos || close == String::npos || close < open)
		return {};

	const Vector2f size = element->GetRenderBox(BoxArea::Border).GetFillSize();
	const String arguments = value.substr(open + 1, close - open - 1);
	Polygon polygon;
	if (value.compare(0, open, "polygon") == 0)
		polygon = MakePolygon(arguments, element, size);
	else if (value.compare(0, open, "circle") == 0 || value.compare(0, open, "ellipse") == 0)
		polygon = MakeEllipse(arguments, value[0] == 'c', element, size);
	else if (value.compare(0, open, "inset") == 0)
		polygon = MakeInset(arguments, element, size);

	return polygon.size() < 3 ? Polygon{} : polygon;
}

bool ClipPath::Contains(const Polygon& polygon, Vector2f point)
{
	bool is_inside = false;
	for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++)
	{
		const Vector2f a = polygon[i];
		const Vector2f b = polygon[j];
		if ((a.y > point.y) != (b.y > point.y) && point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x)
			is_inside = !is_inside;
	}
	return is_inside;
}

static float Cross(Vector2f a, Vector2f b, Vector2f c)
{
	return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

void ClipPath::GenerateMesh(Mesh& mesh, const Polygon& polygon)
{
	float area = 0.f;
	for (size_t i = 0; i < polygon.size(); i++)
	{
		const Vector2f next = polygon[(i + 1) % polygon.size()];
		area += polygon[i].x * next.y - next.x * polygon[i].y;

		Vertex vertex;
		vertex.position = polygon[i];
		vertex.colour = ColourbPremultiplied(255);
		mesh.vertices.push_back(vertex);
	}

	Vector<int> remaining(polygon.size());
	for (size_t i = 0; i < remaining.size(); i++)
		remaining[i] = int(area > 0.f ? i : remaining.size() - 1 - i);

	// Cut off one corner at a time, choosing any corner without another point inside of it.
	while (remaining.size() > 2)
	{
		const size_t count = remaining.size();
		size_t ear = 0;
		for (size_t i = 0; i < count; i++)
		{
			const Vector2f a = polygon[remaining[(i + count - 1) % count]];
			const Vector2f b = polygon[remaining[i]];
			const Vector2f c = polygon[remaining[(i + 1) % count]];
			const bool is_convex = (Cross(a, b, c) >= 0.f);
			const bool is_empty = std::none_of(remaining.begin(), remaining.end(), [&](int index) {
				const Vector2f point = polygon[index];
				return point != a && point != b && point != c && Cross(a, b, point) >= 0.f && Cross(b, c, point) >= 0.f && Cross(c, a, point) >= 0.f;
			});
			if (is_convex && is_empty)
			{
				ear = i;
				break;
			}
		}
		mesh.indices.insert(mesh.indices.end(), {remaining[(ear + count - 1) % count], remaining[(ear + 1) % count], remaining[ear]});
		remaining.erase(remaining.begin() + ear);
	}
}

} // namespace Rml
