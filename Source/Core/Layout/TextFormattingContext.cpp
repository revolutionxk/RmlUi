#include "TextFormattingContext.h"
#include "../../../Include/RmlUi/Core/ComputedValues.h"
#include "../../../Include/RmlUi/Core/Core.h"
#include "../../../Include/RmlUi/Core/ElementText.h"
#include "../../../Include/RmlUi/Core/FontEngineInterface.h"
#include "../../../Include/RmlUi/Core/Math.h"
#include "ContainerBox.h"
#include "LayoutDetails.h"

namespace Rml {

bool TextFormattingContext::IsTextItem(Element* element)
{
	using Style::Display;
	Element* container = element->GetParentNode();
	while (container && container->GetDisplay() == Display::Contents)
		container = container->GetParentNode();
	if (!container || element->GetTagName() != "#text")
		return false;
	const Display display = container->GetDisplay();
	return display == Display::Flex || display == Display::InlineFlex || display == Display::Grid || display == Display::InlineGrid;
}

UniquePtr<LayoutBox> TextFormattingContext::Format(ContainerBox* parent_container, Element* element, const Box* override_initial_box)
{
	ElementText* text = rmlui_static_cast<ElementText*>(element);
	auto text_box = MakeUnique<TextBox>(element);
	Box& box = text_box->GetBox();
	if (override_initial_box)
		box = *override_initial_box;
	else
		LayoutDetails::BuildBox(box, LayoutDetails::GetContainingBlock(parent_container, element->GetPosition()).size, element);

	const ComputedValues& computed = element->GetComputedValues();
	const float line_height = computed.line_height().value;
	float ascent = 0.f;
	float descent = 0.f;
	if (const FontFaceHandle font_face_handle = element->GetFontFaceHandle())
	{
		const FontMetrics& metrics = GetFontEngineInterface()->GetFontMetrics(font_face_handle);
		ascent = metrics.ascent;
		descent = metrics.descent;
	}
	const float first_baseline = Math::Round(0.5f * (line_height - ascent - descent) + ascent);

	constexpr bool trim_whitespace_prefix = true;
	constexpr bool decode_escape_characters = true;
	constexpr bool allow_empty = false;

	const float available_width = Math::Max(box.GetSize().x, 0.f);
	struct TextLine {
		String text;
		float width;
	};
	Vector<TextLine> lines;
	float text_width = 0.f;
	int line_begin = 0;
	for (bool reached_end = false; !reached_end;)
	{
		TextLine line = {};
		int line_length = 0;
		reached_end = text->GenerateLine(line.text, line_length, line.width, line_begin, available_width, 0.f, trim_whitespace_prefix,
			decode_escape_characters, allow_empty);
		line_begin += line_length;
		reached_end |= (line_length == 0);
		text_width = Math::Max(text_width, line.width);
		lines.push_back(std::move(line));
	}

	text->ClearLines();
	float baseline = first_baseline;
	for (TextLine& line : lines)
	{
		const float free_space = available_width - line.width;
		const float offset = (computed.text_align() == Style::TextAlign::Center ? 0.5f * free_space
				: computed.text_align() == Style::TextAlign::Right              ? free_space
																				: 0.f);
		text->AddLine({Math::Max(offset, 0.f), baseline}, std::move(line.text));
		baseline += line_height;
	}

	if (box.GetSize().y < 0.f)
		box.SetContent({available_width, line_height * (float)lines.size()});
	text_box->SetContent(text_width, baseline - line_height);
	text_box->Close();
	return text_box;
}

} // namespace Rml
