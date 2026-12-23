#pragma once

#include "../../../Include/RmlUi/Core/Types.h"
#include "FormattingContext.h"
#include "ReplacedFormattingContext.h"

namespace Rml {

class ElementText;

/**
    Formats text placed directly inside of a flex or grid container, where the text itself becomes an item of the container.
*/
class TextFormattingContext final : public FormattingContext {
public:
	/// Returns true if the element is text that should be formatted by this context.
	static bool IsTextItem(Element* element);

	static UniquePtr<LayoutBox> Format(ContainerBox* parent_container, Element* element, const Box* override_initial_box);
};

class TextBox final : public ReplacedBox {
public:
	TextBox(Element* element) : ReplacedBox(element) {}

	void SetContent(float in_text_width, float in_baseline)
	{
		text_width = in_text_width;
		baseline = in_baseline;
	}

	float GetShrinkToFitWidth() const override { return text_width; }
	bool GetBaselineOfLastLine(float& out_baseline) const override
	{
		out_baseline = baseline;
		return true;
	}

private:
	float text_width = 0.f;
	float baseline = 0.f;
};

} // namespace Rml
