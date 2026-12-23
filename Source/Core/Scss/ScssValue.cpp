#include "ScssValue.h"
#include "../../../Include/RmlUi/Core/StringUtilities.h"
#include <cmath>

namespace Rml::Scss {

static String FormatNumber(double number)
{
	String text = CreateString("%.6f", number);
	text.erase(text.find_last_not_of('0') + 1);
	if (text.back() == '.')
		text.pop_back();
	return text == "-0" ? "0" : text;
}

Value Value::MakeBoolean(bool value)
{
	Value result;
	result.type = Type::Boolean;
	result.number = (value ? 1.0 : 0.0);
	return result;
}

Value Value::MakeNumber(double number, String unit)
{
	Value result;
	result.type = Type::Number;
	result.number = number;
	result.text = std::move(unit);
	return result;
}

Value Value::MakeWord(String text)
{
	Value result;
	result.type = Type::Word;
	result.text = std::move(text);
	return result;
}

Value Value::MakeQuoted(String text)
{
	Value result = MakeWord(std::move(text));
	result.type = Type::Quoted;
	return result;
}

Value Value::MakeList(Vector<Value> items, char separator)
{
	Value result;
	result.type = Type::List;
	result.items = std::move(items);
	result.separator = separator;
	return result;
}

Value Value::MakeMap(Vector<Value> keys_and_values)
{
	Value result = MakeList(std::move(keys_and_values), ',');
	result.type = Type::Map;
	return result;
}

Vector<Value> Value::GetElements() const
{
	if (type == Type::List)
		return items;
	if (type != Type::Map)
		return {*this};
	Vector<Value> pairs;
	for (size_t i = 0; i + 1 < items.size(); i += 2)
		pairs.push_back(MakeList({items[i], items[i + 1]}, ' '));
	return pairs;
}

const Value* Value::Find(const Value& key) const
{
	for (size_t i = 0; type == Type::Map && i + 1 < items.size(); i += 2)
	{
		if (items[i] == key)
			return &items[i + 1];
	}
	return nullptr;
}

void Value::Set(const Value& key, Value value)
{
	if (const Value* found = Find(key))
	{
		items[size_t(found - items.data())] = std::move(value);
		return;
	}
	type = Type::Map;
	separator = ',';
	items.push_back(key);
	items.push_back(std::move(value));
}

String Value::ToCss() const
{
	switch (type)
	{
	case Type::Null: return {};
	case Type::Boolean: return number != 0.0 ? "true" : "false";
	case Type::Number: return FormatNumber(number) + text;
	case Type::Word: return text;
	case Type::Quoted:
	{
		const char quote = (text.find('"') == String::npos ? '"' : '\'');
		return quote + text + quote;
	}
	case Type::List:
	case Type::Map: break;
	}

	String result;
	for (size_t i = 0; i < items.size(); i++)
	{
		const String item = items[i].ToCss();
		if (item.empty())
			continue;
		if (!result.empty())
			result += (type == Type::Map && i % 2 == 1 ? ": " : separator == ',' ? ", " : " ");
		result += item;
	}
	return type == Type::Map ? "(" + result + ")" : result;
}

String Value::ToPlain() const
{
	if (type == Type::Quoted)
		return text;
	if (type != Type::List)
		return ToCss();
	String result;
	for (const Value& item : items)
		result += (result.empty() ? "" : separator == ',' ? ", " : " ") + item.ToPlain();
	return result;
}

bool operator==(const Value& a, const Value& b)
{
	if (a.IsText() && b.IsText())
		return a.text == b.text;
	if (a.type != b.type)
		return false;
	if (a.type == Value::Type::Number)
		return std::abs(a.number - b.number) < 1e-9 && a.text == b.text;
	return a.number == b.number && a.items == b.items;
}

} // namespace Rml::Scss
