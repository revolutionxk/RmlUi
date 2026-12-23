#include "ScssSheet.h"
#include "../ValueList.h"
#include <algorithm>
#include <ctype.h>

namespace Rml::Scss {

static constexpr size_t MAX_EXTENDED_SELECTORS = 4096;

void Sheet::AddDeclaration(const String& media, const StringList& selectors, const String& declaration, int line)
{
	if (rules.empty() || rules.back().is_block || rules.back().media != media || rules.back().selectors != selectors)
		rules.push_back({media, selectors, {}, false});
	rules.back().lines.push_back({line, declaration});
}

void Sheet::AddBlock(const String& media, const String& head, const Sheet& contents, int line)
{
	rules.push_back({media, {}, {{line, head + " {" + contents.Write(line) + " }"}}, true});
}

void Sheet::Extend(const String& target, const StringList& selectors)
{
	extensions.push_back({target, selectors});
}

static bool IsPlaceholder(const String& selector)
{
	const size_t index = selector.find('%');
	return index != String::npos && index + 1 < selector.size() && isalpha((unsigned char)selector[index + 1]);
}

// Finds a simple selector such as '.item', but not as a part of a longer name such as '.items'.
static size_t FindSimpleSelector(const String& selector, const String& target)
{
	const auto IsNameCharacter = [](char c) { return isalnum((unsigned char)c) || c == '-' || c == '_'; };
	for (size_t index = selector.find(target); index != String::npos; index = selector.find(target, index + 1))
	{
		const size_t end = index + target.size();
		const bool is_begin = (!IsNameCharacter(target.front()) || index == 0 || !IsNameCharacter(selector[index - 1]));
		if (is_begin && (end == selector.size() || !IsNameCharacter(selector[end])))
			return index;
	}
	return String::npos;
}

StringList Sheet::GetExtendedSelectors(const StringList& selectors) const
{
	StringList result = selectors;
	for (size_t i = 0; i < result.size() && result.size() < MAX_EXTENDED_SELECTORS; i++)
	{
		for (const Extension& extension : extensions)
		{
			const String selector = result[i];
			const size_t index = FindSimpleSelector(selector, extension.target);
			if (index == String::npos)
				continue;
			for (const String& extender : extension.selectors)
			{
				String extended = selector;
				extended.replace(index, extension.target.size(), extender);
				if (std::find(result.begin(), result.end(), extended) == result.end())
					result.push_back(std::move(extended));
			}
		}
	}
	result.erase(std::remove_if(result.begin(), result.end(), IsPlaceholder), result.end());
	return result;
}

String Sheet::Write(int first_line) const
{
	String result;
	String open_media;
	int current_line = first_line;
	const auto Add = [&](int line, const String& text) {
		if (current_line < line)
		{
			result.append(size_t(line - current_line), '\n');
			current_line = line;
		}
		result += ' ' + text;
		current_line += (int)std::count(text.begin(), text.end(), '\n');
	};

	for (const Rule& rule : rules)
	{
		const StringList selectors = GetExtendedSelectors(rule.selectors);
		if (selectors.empty() && !rule.selectors.empty())
			continue;

		if (open_media != rule.media)
		{
			if (!open_media.empty())
				result += " }";
			if (!rule.media.empty())
				result += " @media " + rule.media + " {";
			open_media = rule.media;
		}

		if (!selectors.empty())
		{
			Add(rule.lines.front().number, JoinValues(selectors, ", ") + " {");
		}
		for (const Line& line : rule.lines)
			Add(line.number, line.text);
		if (!selectors.empty())
			result += " }";
	}

	if (!open_media.empty())
		result += " }";
	return result;
}

} // namespace Rml::Scss
