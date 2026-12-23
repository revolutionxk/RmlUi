#include "GridTemplate.h"
#include "../../../Include/RmlUi/Core/Math.h"
#include "../../../Include/RmlUi/Core/PropertyParser.h"
#include "../../../Include/RmlUi/Core/StringUtilities.h"
#include "../../../Include/RmlUi/Core/StyleSheetSpecification.h"
#include <algorithm>
#include <stdlib.h>

namespace Rml {

static constexpr int MAX_REPETITIONS = 1000;

void GridTrackList::Append(const Vector<GridTrack>& other_tracks, const Vector<StringList>& other_line_names)
{
	RMLUI_ASSERT(other_line_names.size() == other_tracks.size() + 1);
	line_names.back().insert(line_names.back().end(), other_line_names.front().begin(), other_line_names.front().end());
	line_names.insert(line_names.end(), other_line_names.begin() + 1, other_line_names.end());
	tracks.insert(tracks.end(), other_tracks.begin(), other_tracks.end());
}

void GridTrackList::ExpandAutoRepeat(int count)
{
	if (repeated_tracks.empty())
		return;

	GridTrackList expanded;
	expanded.tracks.assign(tracks.begin(), tracks.begin() + repeat_position);
	expanded.line_names.assign(line_names.begin(), line_names.begin() + repeat_position + 1);
	for (int i = 0; i < count; i++)
		expanded.Append(repeated_tracks, repeated_line_names);

	Vector<StringList> names_after(line_names.begin() + repeat_position, line_names.end());
	names_after.front().clear();
	expanded.Append({tracks.begin() + repeat_position, tracks.end()}, names_after);
	*this = std::move(expanded);
}

static bool SplitFunction(const String& value, String& name, StringList& arguments)
{
	const size_t open = value.find('(');
	if (open == String::npos || value.back() != ')')
		return false;
	name = StringUtilities::ToLower(value.substr(0, open));
	arguments.clear();
	StringUtilities::ExpandString(arguments, value.substr(open + 1, value.size() - open - 2), ',', '(', ')');
	return true;
}

static void SplitTracks(StringList& words, const String& value)
{
	String word;
	int depth = 0;
	const auto Submit = [&] {
		if (!word.empty())
			words.push_back(std::move(word));
		word.clear();
	};
	for (const char character : value)
	{
		if (depth == 0 && StringUtilities::IsWhitespace(character))
		{
			Submit();
			continue;
		}
		if (depth == 0 && character == '[')
			Submit();
		depth += int(character == '(' || character == '[') - int(character == ')' || character == ']');
		word += character;
		if (depth == 0 && character == ']')
			Submit();
	}
	Submit();
}

static bool ParseTrackSize(GridTrackSize& size, const String& value)
{
	static const UnorderedMap<String, GridTrackSize::Type> keywords = {
		{"auto", GridTrackSize::Type::Auto},
		{"min-content", GridTrackSize::Type::MinContent},
		{"max-content", GridTrackSize::Type::MaxContent},
	};
	const String word = StringUtilities::ToLower(value);
	const auto it = keywords.find(word);
	if (it != keywords.end())
	{
		size.type = it->second;
		return true;
	}

	if (StringUtilities::EndsWith(word, "fr"))
	{
		char* end = nullptr;
		size.fraction = strtof(word.c_str(), &end);
		size.type = GridTrackSize::Type::Fraction;
		return end == word.c_str() + word.size() - 2 && size.fraction >= 0.f;
	}

	size.type = GridTrackSize::Type::Length;
	return StyleSheetSpecification::GetParser("length_percent")->ParseValue(size.length, value, {});
}

static bool ParseTrack(GridTrack& track, const String& value)
{
	String name;
	StringList arguments;
	if (SplitFunction(value, name, arguments))
	{
		if (name == "minmax")
			return arguments.size() == 2 && ParseTrackSize(track.min, arguments[0]) && ParseTrackSize(track.max, arguments[1]) &&
				track.min.type != GridTrackSize::Type::Fraction;
		if (name == "fit-content")
		{
			track.fit_content = true;
			return arguments.size() == 1 && ParseTrackSize(track.max, arguments[0]) && track.max.type == GridTrackSize::Type::Length;
		}
	}

	if (!ParseTrackSize(track.max, value))
		return false;
	if (track.max.type != GridTrackSize::Type::Fraction)
		track.min = track.max;
	return true;
}

static bool ParseTracks(GridTrackList& list, const String& value, bool allow_repeat)
{
	StringList words;
	SplitTracks(words, value);
	for (const String& word : words)
	{
		if (word.front() == '[')
		{
			if (word.back() != ']')
				return false;
			StringUtilities::ExpandString(list.line_names.back(), word.substr(1, word.size() - 2), ' ', true);
			continue;
		}

		if (StringUtilities::StartsWith(word, "repeat("))
		{
			const size_t comma = word.find(',');
			if (!allow_repeat || comma == String::npos || word.back() != ')')
				return false;

			const String count = StringUtilities::StripWhitespace(StringView(word, 7, comma - 7));
			GridTrackList repeated;
			if (!ParseTracks(repeated, word.substr(comma + 1, word.size() - comma - 2), false) || repeated.tracks.empty())
				return false;

			if (count == "auto-fill" || count == "auto-fit")
			{
				if (!list.repeated_tracks.empty())
					return false;
				for (GridTrack& track : repeated.tracks)
					track.collapses = (count == "auto-fit");
				list.repeat_position = list.tracks.size();
				list.repeated_tracks = std::move(repeated.tracks);
				list.repeated_line_names = std::move(repeated.line_names);
				continue;
			}

			const int repetitions = atoi(count.c_str());
			if (repetitions < 1)
				return false;
			for (int i = 0; i < Math::Min(repetitions, MAX_REPETITIONS); i++)
				list.Append(repeated.tracks, repeated.line_names);
			continue;
		}

		GridTrack track;
		if (!ParseTrack(track, word))
			return false;
		list.tracks.push_back(std::move(track));
		list.line_names.emplace_back();
	}
	return true;
}

bool ParseGridTrackList(GridTrackList& list, const String& value)
{
	return value == "none" || ParseTracks(list, value, true);
}

bool ParseGridAreas(GridAreas& areas, const String& value)
{
	if (value == "none")
		return true;

	Vector<StringList> rows;
	for (size_t begin = value.find_first_of("\"'"); begin != String::npos; begin = value.find_first_of("\"'", begin))
	{
		const size_t end = value.find(value[begin], begin + 1);
		if (end == String::npos)
			return false;
		StringList cells;
		StringUtilities::ExpandString(cells, value.substr(begin + 1, end - begin - 1), ' ', true);
		if (cells.empty() || (!rows.empty() && rows.front().size() != cells.size()))
			return false;
		rows.push_back(std::move(cells));
		begin = end + 1;
	}
	if (rows.empty())
		return false;

	areas.num_rows = (int)rows.size();
	areas.num_columns = (int)rows.front().size();
	Vector<int> num_cells;
	for (int row = 0; row < areas.num_rows; row++)
	{
		for (int column = 0; column < areas.num_columns; column++)
		{
			const String& name = rows[row][column];
			if (name.find_first_not_of('.') == String::npos)
				continue;
			auto it = std::find_if(areas.areas.begin(), areas.areas.end(), [&name](const GridArea& area) { return area.name == name; });
			if (it == areas.areas.end())
			{
				areas.areas.push_back({name, column, column + 1, row, row + 1});
				num_cells.push_back(1);
				continue;
			}
			it->column_begin = Math::Min(it->column_begin, column);
			it->column_end = Math::Max(it->column_end, column + 1);
			it->row_end = row + 1;
			num_cells[it - areas.areas.begin()]++;
		}
	}

	for (size_t i = 0; i < areas.areas.size(); i++)
	{
		const GridArea& area = areas.areas[i];
		if (num_cells[i] != (area.column_end - area.column_begin) * (area.row_end - area.row_begin))
			return false;
	}
	return true;
}

bool ParseGridLine(GridLine& line, const String& value)
{
	StringList words;
	StringUtilities::ExpandString(words, value, ' ', true);
	if (words.empty())
		return false;
	if (words.size() == 1 && words[0] == "auto")
		return true;

	for (const String& word : words)
	{
		char* end = nullptr;
		const long number = strtol(word.c_str(), &end, 10);
		if (word == "span" && !line.is_span)
			line.is_span = true;
		else if (*end == '\0' && number != 0 && line.number == 0)
			line.number = Math::Clamp((int)number, -MAX_REPETITIONS, MAX_REPETITIONS);
		else if (*end != '\0' && line.name.empty() && word != "auto")
			line.name = word;
		else
			return false;
	}
	return !line.is_span || line.number > 0 || (line.number == 0 && !line.name.empty());
}

bool ExpandGridLines(StringList& lines, const String& value, size_t num_lines)
{
	StringUtilities::ExpandString(lines, value, '/');
	if (lines.empty() || lines.size() > num_lines)
		return false;

	while (lines.size() < num_lines)
	{
		// The order of the lines is start and end, or row-start, column-start, row-end, and column-end.
		const size_t source = (lines.size() >= 2 ? lines.size() - 2 : 0);
		GridLine line;
		const bool is_name = ParseGridLine(line, lines[source]) && !line.is_span && line.number == 0 && !line.name.empty();
		lines.push_back(is_name ? lines[source] : "auto");
	}
	return true;
}

bool ExpandGridTemplate(StringList& values, const String& value)
{
	if (value == "none")
	{
		values = {"none", "none", "none"};
		return true;
	}

	const size_t slash = value.rfind('/');
	const String rows = StringUtilities::StripWhitespace(StringView(value, 0, slash));
	const String columns = (slash == String::npos ? "none" : StringUtilities::StripWhitespace(StringView(value, slash + 1)));
	if (rows.find_first_of("\"'") == String::npos)
	{
		values = {rows, columns, "none"};
		return slash != String::npos;
	}

	// Each string may be followed by the size of its row.
	String areas;
	String sizes;
	for (size_t index = 0; index < rows.size();)
	{
		const size_t begin = rows.find_first_of("\"'", index);
		const String between = StringUtilities::StripWhitespace(StringView(rows, index, begin - index));
		if (!areas.empty())
			sizes += (between.empty() ? "auto" : between) + " ";
		else
			sizes += between;
		if (begin == String::npos)
			break;
		const size_t end = rows.find(rows[begin], begin + 1);
		if (end == String::npos)
			return false;
		areas += rows.substr(begin, end - begin + 1) + " ";
		index = end + 1;
		if (index >= rows.size())
			sizes += "auto";
	}
	values = {StringUtilities::StripWhitespace(sizes), columns, StringUtilities::StripWhitespace(areas)};
	return true;
}

} // namespace Rml
