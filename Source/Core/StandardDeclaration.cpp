#include "StandardDeclaration.h"
#include "../../Include/RmlUi/Core/Property.h"
#include "../../Include/RmlUi/Core/PropertyParser.h"
#include "../../Include/RmlUi/Core/StringUtilities.h"
#include "../../Include/RmlUi/Core/StyleSheetSpecification.h"
#include "ValueList.h"
#include <algorithm>
#include <stdlib.h>

namespace Rml {

using KeywordMap = UnorderedMap<String, String>;
using ExpandFunction = void (*)(DeclarationList& declarations, const String& name, const String& value);

static bool IsAnyOf(const String& word, std::initializer_list<const char*> options)
{
	return std::any_of(options.begin(), options.end(), [&word](const char* option) { return word == option; });
}

static String Rename(const String& word, const KeywordMap& names)
{
	const auto it = names.find(word);
	return it != names.end() ? it->second : word;
}

static bool IsFunction(const String& word, const char* function)
{
	return StringUtilities::StartsWith(word, String(function) + "(");
}

static String GetFunctionArguments(const String& function)
{
	const size_t open = function.find('(');
	const size_t close = function.rfind(')');
	const bool is_valid = (open != String::npos && close != String::npos && open < close);
	return is_valid ? StringUtilities::StripWhitespace(function.substr(open + 1, close - open - 1)) : String();
}

static bool IsLength(const String& word)
{
	Property property;
	return StyleSheetSpecification::GetParser("length_percent")->ParseValue(property, word, {});
}

static bool IsLineStyle(const String& word)
{
	return IsAnyOf(word, {"solid", "dashed", "dotted", "double", "groove", "ridge", "inset", "outset"});
}

static void Ignore(DeclarationList& /*declarations*/, const String& /*name*/, const String& /*value*/) {}

static void ExpandBorder(DeclarationList& declarations, const String& name, const String& value)
{
	StringList words = SplitWords(value);
	if (std::any_of(words.begin(), words.end(), [](const String& word) { return word == "none" || word == "hidden"; }))
	{
		declarations.emplace_back(name + "-width", "0px");
		return;
	}
	if (name == "outline")
		words.erase(std::remove_if(words.begin(), words.end(), IsLineStyle), words.end());

	// Our shorthands require the values to be in order of width, style, and color.
	const auto GetOrder = [](const String& word) { return IsLength(word) ? 0 : IsLineStyle(word) ? 1 : 2; };
	std::stable_sort(words.begin(), words.end(), [&](const String& a, const String& b) { return GetOrder(a) < GetOrder(b); });
	if (!words.empty())
		declarations.emplace_back(name, JoinValues(words, " "));
}

static void ExpandBorderStyle(DeclarationList& declarations, const String& name, const String& value)
{
	if (value == "none" || value == "hidden")
		declarations.emplace_back(StringUtilities::Replace(name, "-style", "-width"), "0px");
	else if (name != "outline-style")
		declarations.emplace_back(name, value);
}

static void ExpandBorderRadius(DeclarationList& declarations, const String& name, const String& value)
{
	// We don't support any elliptical corners.
	declarations.emplace_back(name, StringUtilities::StripWhitespace(value.substr(0, value.find('/'))));
}

static void ExpandLogicalSides(DeclarationList& declarations, const String& name, const String& value)
{
	const bool is_inline = (name.find("-inline") != String::npos);
	const String box = (StringUtilities::StartsWith(name, "inset") ? String() : name.substr(0, name.find('-')) + "-");
	const String start = box + (is_inline ? "left" : "top");
	const String end = box + (is_inline ? "right" : "bottom");
	const StringList words = SplitWords(value);
	if (!StringUtilities::EndsWith(name, "-end"))
		declarations.emplace_back(start, words.empty() ? value : words.front());
	if (!StringUtilities::EndsWith(name, "-start"))
		declarations.emplace_back(end, words.empty() ? value : words.back());
}

static String ConvertTimingFunction(const String& word)
{
	static const KeywordMap names = {
		{"ease", "cubic-bezier|0.25|0.1|0.25|1"},
		{"ease-in", "cubic-bezier|0.42|0|1|1"},
		{"ease-out", "cubic-bezier|0|0|0.58|1"},
		{"ease-in-out", "cubic-bezier|0.42|0|0.58|1"},
		{"linear", "linear-in-out"},
		{"step-start", "steps|1|start"},
		{"step-end", "steps|1|end"},
	};
	const StringList arguments = SplitCommas(GetFunctionArguments(word));
	if (IsFunction(word, "cubic-bezier") && arguments.size() == 4)
		return "cubic-bezier|" + JoinValues(arguments, "|");
	if (IsFunction(word, "steps") && !arguments.empty())
	{
		const bool jumps_at_start = (arguments.size() > 1 && IsAnyOf(arguments[1], {"start", "jump-start"}));
		return "steps|" + arguments[0] + (jumps_at_start ? "|start" : "|end");
	}
	return Rename(word, names);
}

static String ConvertToSeconds(const String& word)
{
	char* end = nullptr;
	const float number = strtof(word.c_str(), &end);
	return end != word.c_str() && String(end) == "ms" ? CreateString("%gs", number / 1000.f) : word;
}

static void ExpandMotion(DeclarationList& declarations, const String& name, const String& value)
{
	StringList items = SplitCommas(value);
	for (String& item : items)
	{
		StringList words = SplitWords(item);
		for (String& word : words)
			word = ConvertToSeconds(ConvertTimingFunction(word));
		item = JoinValues(words, " ");
	}
	declarations.emplace_back(name, JoinValues(items, ", "));
}

static void ExpandBackground(DeclarationList& declarations, const String& name, const String& value)
{
	const bool is_mask = (name == "mask");
	StringList images, positions, sizes, repeats, origins, clips;
	String color;
	for (const String& layer : SplitCommas(value))
	{
		String image, position, size, repeat, origin, clip;
		const auto Append = [](String& list, const String& word) { list += (list.empty() ? "" : " ") + word; };
		bool is_size = false;
		for (const String& word : SplitWords(StringUtilities::Replace(layer, "/", " / ")))
		{
			if (IsFunction(word, "url") || word.find("gradient(") != String::npos)
				image = StringUtilities::Replace(word, " / ", "/");
			else if (word == "/")
				is_size = true;
			else if (word.find("repeat") != String::npos || word == "round" || word == "space")
				Append(repeat, word);
			else if (IsAnyOf(word, {"border-box", "padding-box", "content-box", "text"}))
				(origin.empty() && word != "text" ? origin : clip) = word;
			else if (IsAnyOf(word, {"scroll", "fixed", "local", "none"}))
				continue;
			else if (IsAnyOf(word, {"left", "right", "top", "bottom", "center", "cover", "contain", "auto"}) || IsLength(word))
				Append(is_size ? size : position, word);
			else
				color = StringUtilities::Replace(word, " / ", "/");
		}
		if (image.empty())
			continue;
		const auto GetValueOr = [](const String& word, const char* default_value) { return word.empty() ? String(default_value) : word; };
		images.push_back(image);
		positions.push_back(GetValueOr(position, "0% 0%"));
		sizes.push_back(GetValueOr(size, "auto"));
		repeats.push_back(GetValueOr(repeat, "repeat"));
		origins.push_back(GetValueOr(origin, "padding-box"));
		clips.push_back(clip.empty() ? origins.back() : clip);
	}

	const String prefix = (is_mask ? "mask" : "background");
	if (images.empty() && (!color.empty() || value.find("var(") != String::npos))
	{
		declarations.emplace_back(prefix + (is_mask ? "-image" : "-color"), color.empty() ? value : color);
		return;
	}
	declarations.emplace_back(prefix + "-image", images.empty() ? "none" : JoinValues(images, ", "));
	if (!is_mask)
		declarations.emplace_back("background-color", color.empty() ? "transparent" : color);
	if (images.empty())
		return;
	declarations.emplace_back(prefix + "-position", JoinValues(positions, ", "));
	declarations.emplace_back(prefix + "-size", JoinValues(sizes, ", "));
	declarations.emplace_back(prefix + "-repeat", JoinValues(repeats, ", "));
	if (!is_mask)
	{
		declarations.emplace_back("background-origin", JoinValues(origins, ", "));
		declarations.emplace_back("background-clip", JoinValues(clips, ", "));
	}
}

static void ExpandFilter(DeclarationList& declarations, const String& name, const String& value)
{
	StringList filters = SplitWords(value);
	for (String& filter : filters)
	{
		if (!IsFunction(filter, "drop-shadow"))
			continue;
		// Place the color first.
		StringList words = SplitWords(GetFunctionArguments(filter));
		std::stable_partition(words.begin(), words.end(), [](const String& word) { return !IsLength(word); });
		if (!words.empty() && IsLength(words.front()))
			words.insert(words.begin(), "black");
		filter = "drop-shadow(" + JoinValues(words, " ") + ")";
	}
	declarations.emplace_back(name, JoinValues(filters, " "));
}

static void ExpandTransform(DeclarationList& declarations, const String& name, const String& value)
{
	StringList functions = SplitWords(value);
	for (String& function : functions)
	{
		if (IsFunction(function, "translate") && SplitCommas(GetFunctionArguments(function)).size() == 1)
			function = "translateX(" + GetFunctionArguments(function) + ")";
	}
	declarations.emplace_back(name, JoinValues(functions, " "));
}

static void ExpandFontFamily(DeclarationList& declarations, const String& name, const String& value)
{
	// Use the first font, since we don't support any fallback here. Generic families do not refer to any particular font.
	for (const String& family : SplitCommas(value))
	{
		if (!IsAnyOf(family, {"serif", "sans-serif", "monospace", "cursive", "fantasy", "system-ui"}))
		{
			declarations.emplace_back(name, family);
			return;
		}
	}
}

static void ExpandAspectRatio(DeclarationList& declarations, const String& name, const String& value)
{
	String ratio = StringUtilities::Replace(value, " ", "");
	if (StringUtilities::StartsWith(ratio, "auto") && ratio.size() > 4)
		ratio.erase(0, 4);
	declarations.emplace_back(name, ratio);
}

static void ExpandOpacity(DeclarationList& declarations, const String& name, const String& value)
{
	const bool is_percentage = StringUtilities::EndsWith(value, "%");
	declarations.emplace_back(name, is_percentage ? CreateString("%g", strtof(value.c_str(), nullptr) / 100.f) : value);
}

static void ExpandTextDecoration(DeclarationList& declarations, const String& /*name*/, const String& value)
{
	String line;
	for (const String& word : SplitWords(value))
	{
		if (IsAnyOf(word, {"none", "underline", "overline", "line-through"}))
			line = word;
		else if (IsAnyOf(word, {"solid", "double", "dotted", "dashed", "wavy"}))
			declarations.emplace_back("text-decoration-style", word);
		else if (IsLength(word) || IsAnyOf(word, {"auto", "from-font"}))
			declarations.emplace_back("text-decoration-thickness", word);
		else if (!IsFunction(word, "var"))
			declarations.emplace_back("text-decoration-color", word);
	}
	if (!line.empty() || declarations.empty())
		declarations.emplace_back("text-decoration", line.empty() ? value : line);
}

static void ExpandOverflowWrap(DeclarationList& declarations, const String& /*name*/, const String& value)
{
	declarations.emplace_back("word-break", value == "normal" ? "normal" : "break-word");
}

static void ExpandFlex(DeclarationList& declarations, const String& name, const String& value)
{
	declarations.emplace_back(name, value == "auto" ? "1 1 auto" : value);
}

static void RenameKeyword(DeclarationList& declarations, const String& name, const String& value)
{
	static const UnorderedMap<String, KeywordMap> keywords = {
		{"overflow", {{"clip", "hidden"}, {"overlay", "auto"}}},
		{"overflow-x", {{"clip", "hidden"}, {"overlay", "auto"}}},
		{"overflow-y", {{"clip", "hidden"}, {"overlay", "auto"}}},
		{"pointer-events", {{"all", "auto"}, {"visible", "auto"}}},
		{"text-align", {{"start", "left"}, {"end", "right"}}},
		{"line-height", {{"normal", "1.2"}}},
		{"font-weight", {{"bolder", "bold"}, {"lighter", "300"}}},
		{"image-rendering", {{"crisp-edges", "pixelated"}, {"smooth", "auto"}}},
	};
	declarations.emplace_back(name, Rename(value, keywords.at(name)));
}

static void RenameProperty(DeclarationList& declarations, const String& name, const String& value)
{
	static const KeywordMap names = {
		{"font-color", "color"},
		{"background-image-tint", "background-tint"},
		{"-webkit-text-stroke", "text-stroke"},
		{"-webkit-backdrop-filter", "backdrop-filter"},
		{"-webkit-mask-image", "mask-image"},
		{"-webkit-background-clip", "background-clip"},
	};
	declarations = ExpandStandardDeclaration(Rename(name, names), value);
}

static const UnorderedMap<String, ExpandFunction>& GetExpandFunctions()
{
	static const UnorderedMap<String, ExpandFunction> functions = [] {
		UnorderedMap<String, ExpandFunction> result;
		const auto Add = [&result](ExpandFunction function, std::initializer_list<const char*> names) {
			for (const char* name : names)
				result[name] = function;
		};
		Add(ExpandBorder, {"border", "border-top", "border-right", "border-bottom", "border-left", "outline"});
		Add(ExpandBorderStyle,
			{"border-style", "border-top-style", "border-right-style", "border-bottom-style", "border-left-style", "outline-style"});
		Add(ExpandBorderRadius,
			{"border-radius", "border-top-left-radius", "border-top-right-radius", "border-bottom-right-radius", "border-bottom-left-radius"});
		Add(ExpandLogicalSides,
			{"margin-inline", "margin-inline-start", "margin-inline-end", "margin-block", "margin-block-start", "margin-block-end", "padding-inline",
				"padding-inline-start", "padding-inline-end", "padding-block", "padding-block-start", "padding-block-end", "inset-inline",
				"inset-inline-start", "inset-inline-end", "inset-block", "inset-block-start", "inset-block-end"});
		Add(ExpandMotion,
			{"animation", "animation-duration", "animation-delay", "animation-timing-function", "transition", "transition-duration",
				"transition-delay", "transition-timing-function"});
		Add(ExpandBackground, {"background", "mask"});
		Add(ExpandFilter, {"filter", "backdrop-filter"});
		Add(ExpandTransform, {"transform"});
		Add(ExpandFontFamily, {"font-family"});
		Add(ExpandAspectRatio, {"aspect-ratio"});
		Add(ExpandOpacity, {"opacity"});
		Add(ExpandTextDecoration, {"text-decoration", "text-decoration-line"});
		Add(ExpandOverflowWrap, {"overflow-wrap", "word-wrap"});
		Add(ExpandFlex, {"flex"});
		Add(RenameKeyword, {"overflow", "overflow-x", "overflow-y", "pointer-events", "text-align", "line-height", "font-weight", "image-rendering"});
		Add(RenameProperty,
			{"font-color", "background-image-tint", "-webkit-text-stroke", "-webkit-backdrop-filter", "-webkit-mask-image",
				"-webkit-background-clip"});

		// Properties without any effect here, which are commonly seen in existing style sheets.
		Add(Ignore,
			{"user-select", "-webkit-user-select", "will-change", "isolation", "appearance", "font-smooth", "-webkit-font-smoothing", "touch-action",
				"backface-visibility", "text-rendering", "background-attachment", "scrollbar-gutter", "text-decoration-skip-ink"});
		return result;
	}();
	return functions;
}

DeclarationList ExpandStandardDeclaration(const String& name, const String& declared_value)
{
	// We do not have any browser interface that changes the size of the viewport.
	String value = declared_value;
	for (const char* unit : {"dvh", "svh", "lvh", "dvw", "svw", "lvw"})
	{
		if (value.find(unit) != String::npos)
			value = StringUtilities::Replace(value, unit, unit + 1);
	}

	DeclarationList declarations;
	const auto it = GetExpandFunctions().find(name);
	const bool is_wide_keyword = IsAnyOf(value, {"inherit", "initial", "unset", "revert"});
	if (it != GetExpandFunctions().end() && !is_wide_keyword)
		it->second(declarations, name, value);
	else
		declarations.emplace_back(name, value);
	return declarations;
}

} // namespace Rml
