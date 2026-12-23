#include "ScssExpression.h"
#include "../../../Include/RmlUi/Core/Math.h"
#include "../../../Include/RmlUi/Core/StringUtilities.h"
#include "ScssFunctions.h"
#include <cmath>
#include <ctype.h>
#include <iterator>
#include <stdlib.h>
#include <string.h>

namespace Rml::Scss {

using Type = Value::Type;

static bool IsDigit(char character)
{
	return character >= '0' && character <= '9';
}

static bool IsNameStart(char character)
{
	return isalpha((unsigned char)character) || character == '_' || character == '\\' || (unsigned char)character >= 0x80;
}

static bool IsNameCharacter(char character)
{
	return IsNameStart(character) || IsDigit(character) || character == '-';
}

// Functions where the arguments are not expressions. Only variables are replaced inside of them.
static bool HasRawArguments(const String& function)
{
	return function == "url" || function == "var" || function == "calc" || function == "env" || function == "attr";
}

static Value Compute(const Value& a, char sign, const Value& b)
{
	const bool are_numbers = (a.Is(Type::Number) && b.Is(Type::Number));
	const bool compatible_units = (a.text.empty() || b.text.empty() || a.text == b.text);
	if (sign == '+' && !are_numbers)
	{
		const bool is_quoted = (a.Is(Type::Quoted) || b.Is(Type::Quoted));
		const String joined = a.ToPlain() + b.ToPlain();
		return is_quoted ? Value::MakeQuoted(joined) : Value::MakeWord(joined);
	}
	if (!are_numbers || !compatible_units)
		return Value::MakeWord(a.ToCss() + " " + sign + " " + b.ToCss());

	String unit = (a.text.empty() ? b.text : a.text);
	double number = 0.0;
	switch (sign)
	{
	case '+': number = a.number + b.number; break;
	case '-': number = a.number - b.number; break;
	case '*': number = a.number * b.number; break;
	case '/':
		number = a.number / b.number;
		unit = (a.text == b.text ? String() : a.text);
		break;
	case '%': number = a.number - b.number * std::floor(a.number / b.number); break;
	}
	Value result = Value::MakeNumber(number, std::move(unit));
	result.is_computed = true;
	return result;
}

const Value* Arguments::Get(size_t index, const char* name) const
{
	if (index < values.size())
		return &values[index];
	const auto it = named.find(name);
	return it != named.end() ? &it->second : nullptr;
}

// Some CSS functions have another meaning when they are given a color, such as 'rgba(white, 0.5)' as opposed to 'rgba(255, 255, 255, 0.5)'.
static bool TakesColour(const String& function, const String& text, size_t arguments_index)
{
	if (function != "rgb" && function != "rgba" && function != "saturate" && function != "invert" && function != "grayscale" && function != "opacity")
		return false;
	const size_t begin = text.find_first_not_of(' ', arguments_index);
	return begin != String::npos && (text[begin] == '#' || isalpha((unsigned char)text[begin])) && text.compare(begin, 4, "var(") != 0 &&
		text.compare(begin, 5, "calc(") != 0;
}

bool Expression::IsPlainValue(const String& text, ExpressionInterface& names)
{
	char quote = '\0';
	for (size_t i = 0; i < text.size(); i++)
	{
		const char character = text[i];
		const char previous = (i > 0 ? text[i - 1] : ' ');
		const char next = (i + 1 < text.size() ? text[i + 1] : '\0');
		const bool is_word_start = (StringUtilities::IsWhitespace(previous) || previous == ',' || previous == '(');
		const bool has_space_around = (StringUtilities::IsWhitespace(previous) && StringUtilities::IsWhitespace(next));

		if (quote != '\0' && character == '\\')
			i++;
		else if (quote != '\0')
			quote = (character == quote ? '\0' : quote);
		else if (character == '"' || character == '\'')
			quote = character;
		else if (character == '$' || character == '*' || (character == '(' && is_word_start))
			return false;
		else if ((character == '+' || character == '-' || character == '%') && has_space_around)
			return false;
		else if (is_word_start && IsNameStart(character))
		{
			size_t end = i;
			while (end < text.size() && (IsNameCharacter(text[end]) || text[end] == '.'))
				end++;
			if (end >= text.size() || text[end] != '(')
				continue;
			const String name = text.substr(i, end - i);
			if (names.HasFunction(name) || IsFunctionWithoutCssEquivalent(name) || TakesColour(name, text, end + 1))
				return false;
			if (HasRawArguments(name))
			{
				i = Math::Min(text.find(')', end), text.size());
				if (text.find('$', end) < i)
					return false;
			}
		}
	}
	return true;
}

Value Expression::Evaluate()
{
	Value result = ParseCommaList();
	SkipWhitespace();
	return index == text.size() ? result : Value::MakeWord(text);
}

Arguments Expression::EvaluateArguments()
{
	Arguments arguments;
	for (;;)
	{
		SkipWhitespace();
		if (index >= text.size() || Peek() == ')')
			return arguments;

		const size_t begin_index = index;
		if (Take('$'))
		{
			const String name = ParseName();
			if (Take(':'))
			{
				arguments.named[name] = ParseSpaceList();
				Take(',');
				continue;
			}
			index = begin_index;
		}

		Value value = ParseSpaceList();
		SkipWhitespace();
		if (text.compare(index, 3, "...") == 0)
		{
			index += 3;
			if (value.Is(Type::Map))
			{
				for (size_t i = 0; i + 1 < value.items.size(); i += 2)
					arguments.named[value.items[i].ToPlain()] = value.items[i + 1];
			}
			else
			{
				for (Value& element : value.GetElements())
					arguments.values.push_back(std::move(element));
			}
		}
		else
		{
			arguments.values.push_back(std::move(value));
		}
		if (!Take(','))
			return arguments;
	}
}

Value Expression::ParseCommaList()
{
	Vector<Value> items = {ParseSpaceList()};
	bool is_list = false;
	while (Take(','))
	{
		is_list = true;
		SkipWhitespace();
		if (IsAtEndOfList())
			break;
		items.push_back(ParseSpaceList());
	}
	return is_list ? Value::MakeList(std::move(items), ',') : std::move(items.front());
}

Value Expression::ParseSpaceList()
{
	Vector<Value> items;
	for (SkipWhitespace(); !IsAtEndOfList() && Peek() != ','; SkipWhitespace())
		items.push_back(ParseOr());
	if (items.empty())
		return {};
	return items.size() > 1 ? Value::MakeList(std::move(items), ' ') : std::move(items.front());
}

Value Expression::ParseOr()
{
	Value left = ParseAnd();
	while (TakeWord("or"))
	{
		Value right = ParseAnd();
		if (!left.IsTrue())
			left = std::move(right);
	}
	return left;
}

Value Expression::ParseAnd()
{
	Value left = ParseComparison();
	while (TakeWord("and"))
	{
		Value right = ParseComparison();
		if (left.IsTrue())
			left = std::move(right);
	}
	return left;
}

Value Expression::ParseComparison()
{
	Value left = ParseSum();
	for (;;)
	{
		const size_t begin_index = index;
		SkipWhitespace();
		const char* found = nullptr;
		for (const char* comparison : {"==", "!=", "<=", ">=", "<", ">"})
		{
			if (!found && text.compare(index, strlen(comparison), comparison) == 0)
				found = comparison;
		}
		if (!found)
		{
			index = begin_index;
			return left;
		}

		index += strlen(found);
		const Value right = ParseSum();
		const bool is_equal = (left == right);
		const bool are_numbers = (left.Is(Type::Number) && right.Is(Type::Number));
		const bool is_less = (are_numbers && !is_equal && left.number < right.number);
		const bool is_greater = (are_numbers && !is_equal && left.number > right.number);
		const bool includes_equal = (found[1] == '=');
		switch (found[0])
		{
		case '=': left = Value::MakeBoolean(is_equal); break;
		case '!': left = Value::MakeBoolean(!is_equal); break;
		case '<': left = Value::MakeBoolean(is_less || (includes_equal && is_equal)); break;
		default: left = Value::MakeBoolean(is_greater || (includes_equal && is_equal)); break;
		}
	}
}

Value Expression::ParseSum()
{
	Value left = ParseProduct();
	for (;;)
	{
		// The sign belongs to the next item of a list in 'a -b', as opposed to 'a - b' and 'a-b'.
		const size_t begin_index = index;
		const bool has_space = SkipWhitespace();
		const char sign = Peek();
		if ((sign != '+' && sign != '-') || (has_space && !StringUtilities::IsWhitespace(Peek(1))))
		{
			index = begin_index;
			return left;
		}
		index++;
		left = Compute(left, sign, ParseProduct());
	}
}

Value Expression::ParseProduct()
{
	Value left = ParseSigned();
	for (;;)
	{
		const size_t begin_index = index;
		const bool has_space = SkipWhitespace();
		const char sign = Peek();
		if (sign != '*' && sign != '/' && !(sign == '%' && (StringUtilities::IsWhitespace(Peek(1)) || Peek(1) == '$')))
		{
			index = begin_index;
			return left;
		}
		index++;

		// The slash is also a separator in CSS, only divide when one of the sides is not a literal value.
		const Value right = ParseSigned();
		const bool are_numbers = (left.Is(Type::Number) && right.Is(Type::Number));
		if (sign == '/' && !(are_numbers && (allow_division || left.is_computed || right.is_computed)))
			left = Value::MakeWord(left.ToCss() + (has_space ? " / " : "/") + right.ToCss());
		else
			left = Compute(left, sign, right);
	}
}

Value Expression::ParseSigned()
{
	SkipWhitespace();
	if (TakeWord("not"))
		return Value::MakeBoolean(!ParseSigned().IsTrue());

	const char sign = Peek();
	if ((sign == '-' || sign == '+') && (Peek(1) == '$' || Peek(1) == '('))
	{
		index++;
		Value value = ParseTerm();
		if (!value.Is(Type::Number))
			return Value::MakeWord(sign + value.ToCss());
		value.number = (sign == '-' ? -value.number : value.number);
		return value;
	}
	return ParseTerm();
}

Value Expression::ParseTerm()
{
	const char character = Peek();
	const char next = Peek(1);
	const bool has_sign = (character == '-' || character == '+');
	if (IsDigit(character) || (character == '.' && IsDigit(next)) || (has_sign && (IsDigit(next) || (next == '.' && IsDigit(Peek(2))))))
		return ParseNumber();

	switch (character)
	{
	case '"':
	case '\'': return ParseString();
	case '(': return ParseParentheses();
	case '$': index++; return ParseVariable(ParseName());
	case '&': index++; return ParseVariable("&");
	case '[':
	{
		const size_t end = text.find(']', index);
		const size_t length = (end == String::npos ? text.size() : end + 1) - index;
		index += length;
		return Value::MakeWord(text.substr(index - length, length));
	}
	default: break;
	}

	if (IsNameStart(character) || (character == '-' && (IsNameStart(next) || next == '-')))
	{
		// Names may contain dots when they refer to modules, such as in 'theme.$color', but also in file names.
		String word = ParseName();
		while (Peek() == '.' && (IsNameStart(Peek(1)) || Peek(1) == '$'))
		{
			index++;
			if (Peek() == '$')
			{
				index++;
				return ParseVariable(word + "." + ParseName());
			}
			word += "." + ParseName();
		}
		if (Peek() == '(')
			return ParseFunction(word);
		if (word == "true" || word == "false")
			return Value::MakeBoolean(word == "true");
		return word == "null" ? Value() : Value::MakeWord(word);
	}

	const size_t begin_index = index++;
	while (IsNameCharacter(Peek()))
		index++;
	return Value::MakeWord(text.substr(begin_index, index - begin_index));
}

Value Expression::ParseNumber()
{
	const size_t begin_index = index;
	if (Peek() == '-' || Peek() == '+')
		index++;
	while (IsDigit(Peek()) || (Peek() == '.' && IsDigit(Peek(1))))
		index++;
	const double number = atof(text.substr(begin_index, index - begin_index).c_str());

	const size_t unit_index = index;
	if (Peek() == '%')
		index++;
	else
		while (isalpha((unsigned char)Peek()))
			index++;
	return Value::MakeNumber(number, text.substr(unit_index, index - unit_index));
}

Value Expression::ParseString()
{
	const char quote = text[index++];
	String contents;
	while (index < text.size() && Peek() != quote)
	{
		if (Peek() == '\\' && index + 1 < text.size())
			contents += text[index++];
		contents += text[index++];
	}
	index++;
	return Value::MakeQuoted(std::move(contents));
}

Value Expression::ParseParentheses()
{
	index++;
	if (Take(')'))
		return Value::MakeList({}, ',');

	const bool previous_allow_division = allow_division;
	allow_division = true;
	Value result = ParseSpaceList();
	if (Take(':'))
	{
		Value map = Value::MakeMap({});
		map.Set(result, ParseSpaceList());
		while (Take(','))
		{
			SkipWhitespace();
			if (Peek() == ')')
				break;
			const Value key = ParseSpaceList();
			Take(':');
			map.Set(key, ParseSpaceList());
		}
		result = std::move(map);
	}
	else if (SkipWhitespace(), Peek() == ',')
	{
		Vector<Value> items = {std::move(result)};
		while (Take(','))
		{
			SkipWhitespace();
			if (Peek() != ')')
				items.push_back(ParseSpaceList());
		}
		result = Value::MakeList(std::move(items), ',');
	}
	result.is_computed = true;
	Take(')');
	allow_division = previous_allow_division;
	return result;
}

Value Expression::ParseVariable(const String& name)
{
	const Value* variable = names.FindVariable(name);
	Value value = (variable ? *variable : Value());
	value.is_computed = true;
	return value;
}

Value Expression::ParseFunction(const String& name)
{
	if (HasRawArguments(name))
		return Value::MakeWord(name + ParseRawArguments());

	index++;
	const bool previous_allow_division = allow_division;
	allow_division = false;
	const Arguments arguments = EvaluateArguments();
	allow_division = previous_allow_division;
	Take(')');

	Value result;
	if (!names.CallFunction(result, name, arguments) && !CallBuiltInFunction(result, name, arguments))
	{
		String joined_arguments;
		for (const Value& value : arguments.values)
			joined_arguments += (joined_arguments.empty() ? "" : ", ") + value.ToCss();
		result = Value::MakeWord(name + "(" + joined_arguments + ")");
	}
	result.is_computed = true;
	return result;
}

String Expression::ParseRawArguments()
{
	String arguments;
	int depth = 0;
	do
	{
		if (Peek() == '$' && IsNameStart(Peek(1)))
		{
			index++;
			arguments += ParseVariable(ParseName()).ToCss();
			continue;
		}
		depth += int(Peek() == '(') - int(Peek() == ')');
		arguments += text[index++];
	} while (index < text.size() && depth > 0);
	return arguments;
}

String Expression::ParseName()
{
	const size_t begin_index = index;
	while (IsNameCharacter(Peek()))
		index++;
	return text.substr(begin_index, index - begin_index);
}

bool Expression::IsAtEndOfList() const
{
	const char character = Peek();
	return character == '\0' || character == ')' || character == ':' || text.compare(index, 3, "...") == 0;
}

bool Expression::SkipWhitespace()
{
	const size_t begin_index = index;
	while (StringUtilities::IsWhitespace(Peek()))
		index++;
	return index > begin_index;
}

bool Expression::Take(char character)
{
	const size_t begin_index = index;
	SkipWhitespace();
	if (Peek() == character)
	{
		index++;
		return true;
	}
	index = begin_index;
	return false;
}

bool Expression::TakeWord(const char* word)
{
	const size_t begin_index = index;
	SkipWhitespace();
	const size_t length = strlen(word);
	if (text.compare(index, length, word) == 0 && !IsNameCharacter(Peek(length)))
	{
		index += length;
		return true;
	}
	index = begin_index;
	return false;
}

} // namespace Rml::Scss
