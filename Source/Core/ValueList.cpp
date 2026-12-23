#include "ValueList.h"
#include "../../Include/RmlUi/Core/StringUtilities.h"

namespace Rml {

template <typename IsSeparator>
static StringList Split(const String& value, IsSeparator&& is_separator)
{
	StringList items;
	String item;
	int depth = 0;
	char quote = '\0';
	bool is_escaped = false;
	const auto Submit = [&] {
		item = StringUtilities::StripWhitespace(item);
		if (!item.empty())
			items.push_back(std::move(item));
		item.clear();
	};
	for (const char character : value)
	{
		if (is_escaped)
			is_escaped = false;
		else if (character == '\\')
			is_escaped = true;
		else if (quote != '\0')
			quote = (character == quote ? '\0' : quote);
		else if (character == '"' || character == '\'')
			quote = character;
		else if (character == '(' || character == '[')
			depth++;
		else if (character == ')' || character == ']')
			depth--;
		else if (depth == 0 && is_separator(character))
		{
			Submit();
			continue;
		}
		item += character;
	}
	Submit();
	return items;
}

StringList SplitWords(const String& value)
{
	return Split(value, [](char character) { return StringUtilities::IsWhitespace(character); });
}

StringList SplitCommas(const String& value)
{
	return Split(value, [](char character) { return character == ','; });
}

String JoinValues(const StringList& values, const char* separator)
{
	String result;
	for (const String& value : values)
	{
		if (!result.empty())
			result += separator;
		result += value;
	}
	return result;
}

} // namespace Rml
