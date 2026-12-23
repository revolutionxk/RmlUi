#pragma once

#include "../../../Include/RmlUi/Core/Types.h"
#include "FormattingContext.h"

namespace Rml {

class GridContainer;

/**
    Formats a grid container element and its grid items according to grid layout rules.
*/
class GridFormattingContext final : public FormattingContext {
public:
	/// Formats a grid container element and its grid items.
	/// @param[in] parent_container The container box which should act as the new box's parent.
	/// @param[in] element The grid container element.
	/// @param[in] override_initial_box Optionally set the initial box dimensions, otherwise one will be generated based on the element's properties.
	/// @return The layout box representing the grid.
	static UniquePtr<LayoutBox> Format(ContainerBox* parent_container, Element* element, const Box* override_initial_box);

	/// Computes max-content size for a grid container.
	static Vector2f GetMaxContentSize(Element* element);

private:
	GridFormattingContext() = default;

	/// Format the grid and its children.
	/// @param[out] resulting_content_size The final content size of the resulting grid.
	/// @param[out] visible_overflow_size Overflow size in case the contents of the grid overflow its container, propagated to ancestors.
	/// @param[out] scrollable_content_size Total scrollable content size, used for this container.
	/// @param[out] baseline The baseline of the grid, in terms of the vertical distance from its top-left border corner.
	void Format(Vector2f& resulting_content_size, Vector2f& visible_overflow_size, Vector2f& scrollable_content_size, float& baseline) const;

	Vector2f grid_available_content_size; // Negative means indefinite.
	Vector2f grid_content_offset;
	Vector2f grid_min_size;
	Vector2f grid_max_size;

	GridContainer* grid_container_box = nullptr;
	Element* element_grid = nullptr;
};

} // namespace Rml
