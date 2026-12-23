#pragma once

#include "../../Include/RmlUi/Core/Mesh.h"
#include "../../Include/RmlUi/Core/Types.h"

namespace Rml {

class Element;

/**
    Shapes for the 'clip-path' property, resolved to polygons relative to the top-left border corner of their element.

    Supports polygon(), circle(), ellipse(), and inset().
 */
namespace ClipPath {
	using Polygon = Vector<Vector2f>;

	/// Returns the shape declared by the 'clip-path' property of the element, or an empty polygon if there is none.
	Polygon Resolve(Element* element);

	bool Contains(const Polygon& polygon, Vector2f point);

	/// Triangulates the polygon, which may be concave but should not intersect itself.
	void GenerateMesh(Mesh& mesh, const Polygon& polygon);
} // namespace ClipPath

} // namespace Rml
