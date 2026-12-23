#pragma once

#include "../../Include/RmlUi/Core/Box.h"
#include "../../Include/RmlUi/Core/Mesh.h"
#include "../../Include/RmlUi/Core/Types.h"

namespace Rml {

class Element;

/**
    Describes how to place an image within its element, as declared by properties such as 'background-size' and 'background-repeat'.
 */
struct ImageLayer {
	BoxArea clip_area = BoxArea::Padding;
	BoxArea origin_area = BoxArea::Padding;
	String size = "auto";
	String position = "0% 0%";
	String repeat = "repeat";

	/// Returns the size of the image.
	/// @param[in] natural_size The size of the source image, or zero for generated images such as gradients.
	Vector2f ResolveSize(Element* element, Vector2f natural_size) const;

	/// Generates one or more quads covering the visible parts of the image and its repetitions. Texture coordinates are given in pixels of the image.
	/// @param[in] wraps True to let texture coordinates go beyond the size of the image where it repeats, instead of generating separate quads.
	void GenerateMesh(Mesh& mesh, Element* element, Vector2f image_size, bool wraps, ColourbPremultiplied color) const;
};

/// Resolves a position such as 'center', '10px 50%', or 'right 10px bottom 20px' within the given free space.
Vector2f ResolveImagePosition(const String& position, Element* element, Vector2f free_space);

/**
    Describes an image drawn in place of the border, where the image is divided in nine parts.
 */
struct BorderImage {
	String source;
	StringList slices;
	StringList widths;
	StringList outsets;
	StringList repeats;
	bool fill = false;

	bool Parse(const String& value);

	/// Returns the size of the area covered by the image, including the border and any outset.
	Vector2f GetAreaSize(Element* element) const;
	/// Generates the edges and corners. Texture coordinates are given in pixels of the image.
	void GenerateMesh(Mesh& mesh, Element* element, Vector2f image_size, ColourbPremultiplied color) const;
};

} // namespace Rml
