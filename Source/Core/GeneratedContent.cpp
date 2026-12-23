#include "GeneratedContent.h"
#include "../../Include/RmlUi/Core/Element.h"
#include "../../Include/RmlUi/Core/ElementText.h"
#include "../../Include/RmlUi/Core/Factory.h"
#include "../../Include/RmlUi/Core/Log.h"
#include "../../Include/RmlUi/Core/StringUtilities.h"
#include "ElementStyle.h"

namespace Rml {

static int HexValue(char character)
{
	if (character >= '0' && character <= '9')
		return character - '0';
	if (character >= 'a' && character <= 'f')
		return character - 'a' + 10;
	if (character >= 'A' && character <= 'F')
		return character - 'A' + 10;
	return -1;
}

static String ReadQuoted(const String& value, size_t& index)
{
	constexpr int MaxEscapedDigits = 6;
	const char quote = value[index++];
	String text;
	while (index < value.size() && value[index] != quote)
	{
		if (value[index] != '\\' || index + 1 >= value.size())
		{
			text += value[index++];
			continue;
		}

		index++;
		int code = 0;
		int num_digits = 0;
		for (; num_digits < MaxEscapedDigits && index < value.size() && HexValue(value[index]) >= 0; num_digits++)
			code = code * 16 + HexValue(value[index++]);
		if (num_digits == 0)
			text += value[index++];
		else
			text += StringUtilities::ToUTF8((Character)code);
		if (num_digits > 0 && index < value.size() && value[index] == ' ')
			index++;
	}
	index++;
	return text;
}

static void AddText(Element* generated, const String& text)
{
	ElementPtr element = Factory::InstanceElement(generated, "#text", "#text", XMLAttributes());
	if (ElementText* text_element = rmlui_dynamic_cast<ElementText*>(element.get()))
	{
		text_element->SetText(text);
		generated->AppendChild(std::move(element));
	}
}

static void AddImage(Element* generated, const String& source)
{
	XMLAttributes attributes;
	attributes["src"] = source;
	if (ElementPtr element = Factory::InstanceElement(generated, "img", "img", attributes))
		generated->AppendChild(std::move(element));
}

Element* GeneratedContent::Find(const Element* element, const String& tag)
{
	const int num_all_children = element->GetNumChildren(true);
	for (int i = element->GetNumChildren(); i < num_all_children; i++)
	{
		Element* child = element->GetChild(i);
		if (child->GetTagName() == tag)
			return child;
	}
	return nullptr;
}

void GeneratedContent::Build(Element* generated)
{
	while (Element* child = generated->GetFirstChild())
		generated->RemoveChild(child);

	const String value = generated->GetStyle()->GetLocalString(PropertyId::Content);
	const Element* origin = generated->GetParentNode();

	String text;
	const auto SubmitText = [&] {
		if (!text.empty())
			AddText(generated, text);
		text.clear();
	};

	for (size_t index = 0; index < value.size();)
	{
		if (StringUtilities::IsWhitespace(value[index]))
		{
			index++;
			continue;
		}
		if (value[index] == '"' || value[index] == '\'')
		{
			text += ReadQuoted(value, index);
			continue;
		}

		const size_t open = value.find('(', index);
		const size_t close = (open == String::npos ? String::npos : value.find(')', open));
		if (close == String::npos)
			break;
		const String function = value.substr(index, open - index);
		String argument = StringUtilities::StripWhitespace(StringView(value, open + 1, close - open - 1));
		if (argument.size() > 1 && (argument.front() == '"' || argument.front() == '\''))
			argument = argument.substr(1, argument.size() - 2);
		index = close + 1;

		if (function == "attr")
		{
			text += origin->GetAttribute<String>(argument, "");
		}
		else if (function == "url")
		{
			SubmitText();
			AddImage(generated, argument);
		}
		else
		{
			Log::Message(Log::LT_WARNING, "Unknown function '%s' in content of element: %s", function.c_str(), generated->GetAddress().c_str());
		}
	}
	SubmitText();
}

bool GeneratedContent::GeneratesElement(const String& content)
{
	return !content.empty() && content != "none" && content != "normal";
}

} // namespace Rml
