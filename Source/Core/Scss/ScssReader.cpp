#include "ScssReader.h"
#include "../../../Include/RmlUi/Core/StringUtilities.h"

namespace Rml::Scss {

void Reader::Advance()
{
	if (text.source[index] == '\n')
		line++;
	index++;
}

bool Reader::SkipComment()
{
	const String& source = text.source;
	if (source[index] != '/' || index + 1 >= source.size())
		return false;

	// Require some separation in front of line comments, so that we don't mistake the '//' in paths and URLs.
	const char previous = (index > 0 ? source[index - 1] : '\n');
	const bool is_line_comment = (source[index + 1] == '/' && String(" \t\r\n;{},").find(previous) != String::npos);
	if (!is_line_comment && source[index + 1] != '*')
		return false;

	size_t end = (is_line_comment ? source.find('\n', index) : source.find("*/", index + 2));
	end = (end == String::npos ? source.size() : is_line_comment ? end : end + 2);
	while (index < end)
		Advance();
	return true;
}

Statement Reader::ReadStatement()
{
	const String& source = text.source;
	Statement statement;
	int depth = 0;
	char quote = '\0';
	while (index < source.size())
	{
		const char character = source[index];
		if (quote == '\0' && SkipComment())
			continue;

		if (statement.head.empty())
		{
			if (StringUtilities::IsWhitespace(character))
			{
				Advance();
				continue;
			}
			statement.line = line;
		}

		if (quote != '\0' || character == '\\')
		{
			if (character == '\\' && index + 1 < source.size())
			{
				statement.head += character;
				Advance();
			}
			else if (character == quote)
				quote = '\0';
			statement.head += source[index];
			Advance();
			continue;
		}

		if (character == '"' || character == '\'')
			quote = character;
		else if (character == '(' || character == '[' || (character == '{' && !statement.head.empty() && statement.head.back() == '#'))
			depth++;
		else if (depth > 0)
			depth -= int(character == ')' || character == ']' || character == '}');
		else if (character == ';' || character == '{' || character == '}')
		{
			Advance();
			statement.end = character;
			break;
		}
		statement.head += character;
		Advance();
	}
	statement.head = StringUtilities::StripWhitespace(statement.head);
	return statement;
}

SourceText Reader::ReadBlock()
{
	SourceText block{{}, text.path, line};
	int depth = 1;
	char quote = '\0';
	while (index < text.source.size())
	{
		const int begin_line = line;
		if (quote == '\0' && SkipComment())
		{
			block.source.append(size_t(line - begin_line), '\n');
			continue;
		}

		const char character = text.source[index];
		if (quote != '\0' || character == '\\')
		{
			if (character == '\\' && index + 1 < text.source.size())
			{
				block.source += character;
				Advance();
			}
			else if (character == quote)
				quote = '\0';
			block.source += text.source[index];
			Advance();
			continue;
		}

		if (character == '"' || character == '\'')
			quote = character;
		else if (character == '{')
			depth++;
		else if (character == '}' && --depth == 0)
			break;
		block.source += character;
		Advance();
	}
	if (index < text.source.size())
		Advance();
	return block;
}

} // namespace Rml::Scss
