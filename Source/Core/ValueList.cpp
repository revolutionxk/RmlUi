#include "ValueList.h"
#include "../../Include/RmlUi/Core/StringUtilities.h"
#include <ctype.h>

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

static size_t FindCurrentColor(const String& value, size_t begin)
{
	static const String keyword = "currentcolor";
	const auto IsPartOfName = [&value](size_t index) {
		return index < value.size() && (isalnum((unsigned char)value[index]) || String("-_./").find(value[index]) != String::npos);
	};

	char quote = '\0';
	for (size_t i = begin; i < value.size(); i++)
	{
		const char character = value[i];
		if (quote != '\0')
			quote = (character == quote ? '\0' : quote);
		else if (character == '"' || character == '\'')
			quote = character;
		else if ((character == 'c' || character == 'C') && i + keyword.size() <= value.size() &&
			StringUtilities::ToLower(value.substr(i, keyword.size())) == keyword && !(i > 0 && IsPartOfName(i - 1)) &&
			!IsPartOfName(i + keyword.size()))
			return i;
	}
	return String::npos;
}

bool ContainsCurrentColor(const String& value)
{
	return FindCurrentColor(value, 0) != String::npos;
}

bool ReplaceCurrentColor(String& value, const String& color)
{
	bool replaced = false;
	for (size_t index = FindCurrentColor(value, 0); index != String::npos; index = FindCurrentColor(value, index + color.size()))
	{
		value.replace(index, String("currentcolor").size(), color);
		replaced = true;
	}
	return replaced;
}

} // namespace Rml
