#include "ScssFunctions.h"
#include "../../../Include/RmlUi/Core/Math.h"
#include "../../../Include/RmlUi/Core/StringUtilities.h"
#include "../PropertyParserColour.h"
#include "ScssExpression.h"
#include <algorithm>
#include <cmath>

namespace Rml::Scss {

using Type = Value::Type;
using BuiltInFunction = bool (*)(Value& result, const Arguments& arguments);

// -- Arguments --

static const Value* GetNumber(const Arguments& arguments, size_t index, const char* name)
{
	const Value* value = arguments.Get(index, name);
	return value && value->Is(Type::Number) ? value : nullptr;
}

// Returns percentages and plain numbers alike as a fraction.
static double GetFraction(const Value& value)
{
	return value.text == "%" ? value.number * 0.01 : value.number;
}

static bool GetColour(Colourb& colour, const Arguments& arguments, size_t index, const char* name)
{
	const Value* value = arguments.Get(index, name);
	return value && value->Is(Type::Word) && PropertyParserColour::ParseColour(colour, value->text);
}

// Resolves positions that are counted from one, or backwards from the end when negative.
static size_t ResolvePosition(double position, size_t size)
{
	const double index = (position < 0.0 ? position + (double)size : position - 1.0);
	return index >= 0.0 && index < (double)size ? (size_t)index : size;
}

// -- Numbers --

template <double (*Operation)(double)>
static bool Round(Value& result, const Arguments& arguments)
{
	const Value* number = GetNumber(arguments, 0, "number");
	if (!number)
		return false;
	result = Value::MakeNumber(Operation(number->number), number->text);
	return true;
}

template <double (*Operation)(double)>
static bool Trigonometry(Value& result, const Arguments& arguments)
{
	const Value* number = GetNumber(arguments, 0, "number");
	if (!number)
		return false;
	const double to_radians = (number->text == "deg" ? 0.017453292519943295 : number->text == "turn" ? 6.283185307179586 : 1.0);
	result = Value::MakeNumber(Operation(number->number * to_radians));
	return true;
}

template <bool Largest>
static bool FindExtreme(Value& result, const Arguments& arguments)
{
	for (const Value& value : arguments.values)
	{
		if (!value.Is(Type::Number) || (result.Is(Type::Number) && result.text != value.text))
			return false;
		if (!result.Is(Type::Number) || (value.number > result.number) == Largest)
			result = value;
	}
	return result.Is(Type::Number);
}

static bool Divide(Value& result, const Arguments& arguments)
{
	const Value* a = GetNumber(arguments, 0, "number1");
	const Value* b = GetNumber(arguments, 1, "number2");
	if (!a || !b)
		return false;
	result = Value::MakeNumber(a->number / b->number, a->text == b->text ? String() : a->text);
	return true;
}

static bool Percentage(Value& result, const Arguments& arguments)
{
	const Value* number = GetNumber(arguments, 0, "number");
	if (!number)
		return false;
	result = Value::MakeNumber(number->number * 100.0, "%");
	return true;
}

static bool Clamp(Value& result, const Arguments& arguments)
{
	const Value* min = GetNumber(arguments, 0, "min");
	const Value* number = GetNumber(arguments, 1, "number");
	const Value* max = GetNumber(arguments, 2, "max");
	if (!min || !number || !max || min->text != number->text || number->text != max->text)
		return false;
	result = Value::MakeNumber(std::max(min->number, std::min(number->number, max->number)), number->text);
	return true;
}

static bool Power(Value& result, const Arguments& arguments)
{
	const Value* base = GetNumber(arguments, 0, "base");
	const Value* exponent = GetNumber(arguments, 1, "exponent");
	if (!base || !exponent)
		return false;
	result = Value::MakeNumber(std::pow(base->number, exponent->number));
	return true;
}

static bool Random(Value& result, const Arguments& arguments)
{
	const Value* limit = GetNumber(arguments, 0, "limit");
	result = Value::MakeNumber(limit ? std::floor((double)Math::RandomReal(1.f) * limit->number) + 1.0 : (double)Math::RandomReal(1.f));
	return true;
}

static bool GetUnit(Value& result, const Arguments& arguments)
{
	const Value* number = GetNumber(arguments, 0, "number");
	if (!number)
		return false;
	result = Value::MakeQuoted(number->text);
	return true;
}

static bool IsUnitless(Value& result, const Arguments& arguments)
{
	const Value* number = GetNumber(arguments, 0, "number");
	if (!number)
		return false;
	result = Value::MakeBoolean(number->text.empty());
	return true;
}

// -- Colors --

struct ColourHSLA {
	double hue = 0.0; // In degrees
	double saturation = 0.0, lightness = 0.0, alpha = 1.0;
};

static ColourHSLA ToHSLA(Colourb colour)
{
	const double r = colour.red / 255.0, g = colour.green / 255.0, b = colour.blue / 255.0;
	const double max = std::max(r, std::max(g, b));
	const double min = std::min(r, std::min(g, b));
	const double range = max - min;

	ColourHSLA result;
	result.alpha = colour.alpha / 255.0;
	result.lightness = 0.5 * (max + min);
	if (range > 0.0)
	{
		result.saturation = range / (1.0 - std::abs(2.0 * result.lightness - 1.0));
		const double sector = (max == r ? (g - b) / range : max == g ? 2.0 + (b - r) / range : 4.0 + (r - g) / range);
		result.hue = std::fmod(sector * 60.0 + 360.0, 360.0);
	}
	return result;
}

static double Saturated(double value)
{
	return std::max(0.0, std::min(value, 1.0));
}

static Value ToValue(Colourb colour)
{
	return Value::MakeWord(CreateString("#%02x%02x%02x%02x", colour.red, colour.green, colour.blue, colour.alpha));
}

static Value ToValue(const ColourHSLA& hsla)
{
	const double lightness = Saturated(hsla.lightness);
	const double amplitude = Saturated(hsla.saturation) * std::min(lightness, 1.0 - lightness);
	const auto GetChannel = [&](double offset) {
		const double sector = std::fmod(offset + (hsla.hue + 720.0) / 30.0, 12.0);
		const double channel = lightness - amplitude * std::max(-1.0, std::min(std::min(sector - 3.0, 9.0 - sector), 1.0));
		return (byte)std::lround(channel * 255.0);
	};
	return ToValue(Colourb(GetChannel(0.0), GetChannel(8.0), GetChannel(4.0), (byte)std::lround(Saturated(hsla.alpha) * 255.0)));
}

template <double ColourHSLA::* Channel, int Direction>
static bool ShiftChannel(Value& result, const Arguments& arguments)
{
	Colourb colour;
	const Value* amount = GetNumber(arguments, 1, "amount");
	if (!amount || !GetColour(colour, arguments, 0, "color"))
		return false;
	ColourHSLA hsla = ToHSLA(colour);
	const bool is_fraction = (Channel == &ColourHSLA::alpha && amount->text != "%");
	hsla.*Channel += Direction * amount->number * (is_fraction ? 1.0 : 0.01);
	result = ToValue(hsla);
	return true;
}

static bool AdjustHue(Value& result, const Arguments& arguments)
{
	Colourb colour;
	const Value* degrees = GetNumber(arguments, 1, "degrees");
	if (!degrees || !GetColour(colour, arguments, 0, "color"))
		return false;
	ColourHSLA hsla = ToHSLA(colour);
	hsla.hue += std::fmod(degrees->number, 360.0);
	result = ToValue(hsla);
	return true;
}

static bool SetAlpha(Value& result, const Arguments& arguments)
{
	Colourb colour;
	const Value* alpha = GetNumber(arguments, 1, "alpha");
	if (arguments.values.size() + arguments.named.size() != 2 || !alpha || !GetColour(colour, arguments, 0, "color"))
		return false;
	colour.alpha = (byte)std::lround(Saturated(GetFraction(*alpha)) * 255.0);
	result = ToValue(colour);
	return true;
}

static bool Mix(Value& result, const Arguments& arguments)
{
	Colourb colours[2];
	if (!GetColour(colours[0], arguments, 0, "color1") || !GetColour(colours[1], arguments, 1, "color2"))
		return false;
	const Value* weight = GetNumber(arguments, 2, "weight");
	const double percent = (weight ? (weight->text == "%" ? weight->number : weight->number * 100.0) : 50.0);
	Colourb colour;
	PropertyParserColour::ParseColour(colour,
		CreateString("color-mix(in srgb, %s %f%%, %s)", ToValue(colours[0]).text.c_str(), percent, ToValue(colours[1]).text.c_str()));
	result = ToValue(colour);
	return true;
}

static bool Complement(Value& result, const Arguments& arguments)
{
	Colourb colour;
	if (!GetColour(colour, arguments, 0, "color"))
		return false;
	ColourHSLA hsla = ToHSLA(colour);
	hsla.hue += 180.0;
	result = ToValue(hsla);
	return true;
}

static bool Invert(Value& result, const Arguments& arguments)
{
	Colourb colour;
	if (!GetColour(colour, arguments, 0, "color"))
		return false;
	result = ToValue(Colourb(byte(255 - colour.red), byte(255 - colour.green), byte(255 - colour.blue), colour.alpha));
	return true;
}

static bool Grayscale(Value& result, const Arguments& arguments)
{
	Colourb colour;
	if (!GetColour(colour, arguments, 0, "color"))
		return false;
	ColourHSLA hsla = ToHSLA(colour);
	hsla.saturation = 0.0;
	result = ToValue(hsla);
	return true;
}

enum class ColourChange { Adjust, Scale, Change };

// Implements color.adjust(), color.scale(), and color.change(), where each channel is given by its name.
template <ColourChange Change>
static bool ChangeColour(Value& result, const Arguments& arguments)
{
	Colourb colour;
	if (!GetColour(colour, arguments, 0, "color"))
		return false;

	const auto Apply = [&arguments](double& channel, const char* name, double full_value, double number_scale) {
		const auto it = arguments.named.find(name);
		if (it == arguments.named.end() || !it->second.Is(Type::Number))
			return;
		const double amount = (it->second.text == "%" ? it->second.number * 0.01 * full_value : it->second.number * number_scale);
		switch (Change)
		{
		case ColourChange::Adjust: channel += amount; break;
		case ColourChange::Scale: channel += amount / full_value * (amount > 0.0 ? full_value - channel : channel); break;
		case ColourChange::Change: channel = amount; break;
		}
	};

	double red = colour.red, green = colour.green, blue = colour.blue;
	Apply(red, "red", 255.0, 1.0);
	Apply(green, "green", 255.0, 1.0);
	Apply(blue, "blue", 255.0, 1.0);
	const auto ToByte = [](double value) { return (byte)std::lround(std::max(0.0, std::min(value, 255.0))); };
	ColourHSLA hsla = ToHSLA(Colourb(ToByte(red), ToByte(green), ToByte(blue), colour.alpha));
	Apply(hsla.hue, "hue", 360.0, 1.0);
	Apply(hsla.saturation, "saturation", 1.0, 0.01);
	Apply(hsla.lightness, "lightness", 1.0, 0.01);
	Apply(hsla.alpha, "alpha", 1.0, 1.0);
	result = ToValue(hsla);
	return true;
}

template <byte Colourb::* Channel>
static bool GetChannel(Value& result, const Arguments& arguments)
{
	Colourb colour;
	if (!GetColour(colour, arguments, 0, "color"))
		return false;
	result = Value::MakeNumber(colour.*Channel);
	return true;
}

static bool GetAlpha(Value& result, const Arguments& arguments)
{
	Colourb colour;
	if (!GetColour(colour, arguments, 0, "color"))
		return false;
	result = Value::MakeNumber(colour.alpha / 255.0);
	return true;
}

template <double ColourHSLA::* Channel>
static bool GetChannelHSL(Value& result, const Arguments& arguments)
{
	Colourb colour;
	if (!GetColour(colour, arguments, 0, "color"))
		return false;
	const bool is_hue = (Channel == &ColourHSLA::hue);
	result = Value::MakeNumber(ToHSLA(colour).*Channel * (is_hue ? 1.0 : 100.0), is_hue ? "deg" : "%");
	return true;
}

// -- Lists --

static bool GetLength(Value& result, const Arguments& arguments)
{
	const Value* list = arguments.Get(0, "list");
	if (!list)
		return false;
	result = Value::MakeNumber((double)list->GetElements().size());
	return true;
}

static bool GetNth(Value& result, const Arguments& arguments)
{
	const Value* list = arguments.Get(0, "list");
	const Value* position = GetNumber(arguments, 1, "n");
	if (!list || !position)
		return false;
	const Vector<Value> elements = list->GetElements();
	const size_t index = ResolvePosition(position->number, elements.size());
	if (index < elements.size())
		result = elements[index];
	return true;
}

static bool SetNth(Value& result, const Arguments& arguments)
{
	const Value* list = arguments.Get(0, "list");
	const Value* position = GetNumber(arguments, 1, "n");
	const Value* value = arguments.Get(2, "value");
	if (!list || !position || !value)
		return false;
	Vector<Value> elements = list->GetElements();
	const size_t index = ResolvePosition(position->number, elements.size());
	if (index < elements.size())
		elements[index] = *value;
	result = Value::MakeList(std::move(elements), list->separator);
	return true;
}

static char GetSeparator(const Arguments& arguments, size_t index, const Value& a, const Value& b)
{
	const Value* separator = arguments.Get(index, "separator");
	if (separator && separator->text != "auto")
		return separator->text == "comma" ? ',' : ' ';
	return a.Is(Type::List) && a.items.size() > 1 ? a.separator : b.Is(Type::List) ? b.separator : a.Is(Type::List) ? a.separator : ' ';
}

static bool Append(Value& result, const Arguments& arguments)
{
	const Value* list = arguments.Get(0, "list");
	const Value* value = arguments.Get(1, "val");
	if (!list || !value)
		return false;
	Vector<Value> elements = list->GetElements();
	elements.push_back(*value);
	result = Value::MakeList(std::move(elements), GetSeparator(arguments, 2, *list, Value()));
	return true;
}

static bool Join(Value& result, const Arguments& arguments)
{
	const Value* a = arguments.Get(0, "list1");
	const Value* b = arguments.Get(1, "list2");
	if (!a || !b)
		return false;
	Vector<Value> elements = a->GetElements();
	for (Value& element : b->GetElements())
		elements.push_back(std::move(element));
	result = Value::MakeList(std::move(elements), GetSeparator(arguments, 2, *a, *b));
	return true;
}

static bool FindIndex(Value& result, const Arguments& arguments)
{
	const Value* list = arguments.Get(0, "list");
	const Value* value = arguments.Get(1, "value");
	if (!list || !value)
		return false;
	const Vector<Value> elements = list->GetElements();
	const auto it = std::find(elements.begin(), elements.end(), *value);
	if (it != elements.end())
		result = Value::MakeNumber(double(it - elements.begin()) + 1.0);
	return true;
}

static bool Zip(Value& result, const Arguments& arguments)
{
	Vector<Value> rows;
	for (size_t i = 0;; i++)
	{
		Vector<Value> row;
		for (const Value& list : arguments.values)
		{
			const Vector<Value> elements = list.GetElements();
			if (i < elements.size())
				row.push_back(elements[i]);
		}
		if (row.empty() || row.size() < arguments.values.size())
			break;
		rows.push_back(Value::MakeList(std::move(row), ' '));
	}
	result = Value::MakeList(std::move(rows), ',');
	return true;
}

static bool GetSeparatorName(Value& result, const Arguments& arguments)
{
	const Value* list = arguments.Get(0, "list");
	if (!list)
		return false;
	result = Value::MakeWord(list->separator == ',' ? "comma" : "space");
	return true;
}

// -- Maps --

static bool GetFromMap(Value& result, const Arguments& arguments)
{
	const Value* map = arguments.Get(0, "map");
	if (!map || arguments.values.size() + arguments.named.size() < 2)
		return false;
	map = map->Find(*arguments.Get(1, "key"));
	for (size_t i = 2; map && i < arguments.values.size(); i++)
		map = map->Find(arguments.values[i]);
	if (map)
		result = *map;
	return true;
}

static bool HasKey(Value& result, const Arguments& arguments)
{
	Value found;
	if (!GetFromMap(found, arguments))
		return false;
	result = Value::MakeBoolean(arguments.Get(0, "map")->Find(*arguments.Get(1, "key")) != nullptr);
	return true;
}

static bool SetInMap(Value& result, const Arguments& arguments)
{
	if (arguments.values.size() != 3)
		return false;
	result = arguments.values[0];
	result.Set(arguments.values[1], arguments.values[2]);
	return true;
}

static bool MergeMaps(Value& result, const Arguments& arguments)
{
	const Value* a = arguments.Get(0, "map1");
	const Value* b = arguments.Get(1, "map2");
	if (!a || !b)
		return false;
	result = *a;
	for (size_t i = 0; i + 1 < b->items.size(); i += 2)
		result.Set(b->items[i], b->items[i + 1]);
	return true;
}

static bool RemoveFromMap(Value& result, const Arguments& arguments)
{
	const Value* map = arguments.Get(0, "map");
	if (!map)
		return false;
	result = Value::MakeMap({});
	for (size_t i = 0; i + 1 < map->items.size(); i += 2)
	{
		if (std::find(arguments.values.begin() + 1, arguments.values.end(), map->items[i]) == arguments.values.end())
			result.Set(map->items[i], map->items[i + 1]);
	}
	return true;
}

template <size_t Offset>
static bool GetEverySecond(Value& result, const Arguments& arguments)
{
	const Value* map = arguments.Get(0, "map");
	if (!map || (!map->Is(Type::Map) && !map->items.empty()))
		return false;
	Vector<Value> values;
	for (size_t i = Offset; i < map->items.size(); i += 2)
		values.push_back(map->items[i]);
	result = Value::MakeList(std::move(values), ',');
	return true;
}

// -- Strings --

static bool Quote(Value& result, const Arguments& arguments)
{
	const Value* value = arguments.Get(0, "string");
	if (!value)
		return false;
	result = Value::MakeQuoted(value->ToPlain());
	return true;
}

static bool Unquote(Value& result, const Arguments& arguments)
{
	const Value* value = arguments.Get(0, "string");
	if (!value)
		return false;
	result = Value::MakeWord(value->ToPlain());
	return true;
}

template <String (*Operation)(String)>
static bool ChangeCase(Value& result, const Arguments& arguments)
{
	const Value* value = arguments.Get(0, "string");
	if (!value || !value->IsText())
		return false;
	result = *value;
	result.text = Operation(value->text);
	return true;
}

static bool GetStringLength(Value& result, const Arguments& arguments)
{
	const Value* value = arguments.Get(0, "string");
	if (!value)
		return false;
	result = Value::MakeNumber((double)value->ToPlain().size());
	return true;
}

static bool FindInString(Value& result, const Arguments& arguments)
{
	const Value* value = arguments.Get(0, "string");
	const Value* part = arguments.Get(1, "substring");
	if (!value || !part)
		return false;
	const size_t index = value->text.find(part->text);
	if (index != String::npos)
		result = Value::MakeNumber((double)index + 1.0);
	return true;
}

static bool Slice(Value& result, const Arguments& arguments)
{
	const Value* value = arguments.Get(0, "string");
	const Value* begin = GetNumber(arguments, 1, "start-at");
	const Value* end = GetNumber(arguments, 2, "end-at");
	if (!value || !begin)
		return false;
	const size_t begin_index = ResolvePosition(begin->number, value->text.size());
	const size_t end_index = Math::Min(ResolvePosition(end ? end->number : -1.0, value->text.size()) + 1, value->text.size());
	result = *value;
	result.text = (begin_index < end_index ? value->text.substr(begin_index, end_index - begin_index) : String());
	return true;
}

static bool InsertInString(Value& result, const Arguments& arguments)
{
	const Value* value = arguments.Get(0, "string");
	const Value* insert = arguments.Get(1, "insert");
	const Value* position = GetNumber(arguments, 2, "index");
	if (!value || !insert || !position)
		return false;
	result = *value;
	result.text.insert(ResolvePosition(position->number, value->text.size()), insert->text);
	return true;
}

static bool MakeUniqueId(Value& result, const Arguments& /*arguments*/)
{
	static int counter = 0;
	result = Value::MakeWord(CreateString("u%d", ++counter));
	return true;
}

// -- Values --

static bool GetTypeName(Value& result, const Arguments& arguments)
{
	const Value* value = arguments.Get(0, "value");
	if (!value)
		return false;
	Colourb colour;
	const char* name = "string";
	switch (value->type)
	{
	case Type::Null: name = "null"; break;
	case Type::Boolean: name = "bool"; break;
	case Type::Number: name = "number"; break;
	case Type::List: name = "list"; break;
	case Type::Map: name = "map"; break;
	case Type::Word: name = (PropertyParserColour::ParseColour(colour, value->text) ? "color" : "string"); break;
	case Type::Quoted: break;
	}
	result = Value::MakeWord(name);
	return true;
}

static bool Inspect(Value& result, const Arguments& arguments)
{
	const Value* value = arguments.Get(0, "value");
	if (!value)
		return false;
	result = Value::MakeWord(value->Is(Type::Null) ? "null" : value->Is(Type::List) ? "(" + value->ToCss() + ")" : value->ToCss());
	return true;
}

static bool Choose(Value& result, const Arguments& arguments)
{
	const Value* condition = arguments.Get(0, "condition");
	const Value* if_true = arguments.Get(1, "if-true");
	const Value* if_false = arguments.Get(2, "if-false");
	if (!condition || !if_true || !if_false)
		return false;
	result = (condition->IsTrue() ? *if_true : *if_false);
	return true;
}

struct BuiltInFunctionEntry {
	BuiltInFunction function;
	const char* global_name; // Set if the function can also be used without its module.
};

static const UnorderedMap<String, BuiltInFunctionEntry>& GetBuiltInFunctions()
{
	static const UnorderedMap<String, BuiltInFunctionEntry> functions = {
		{"math.div", {Divide, nullptr}},
		{"math.percentage", {Percentage, "percentage"}},
		{"math.round", {Round<std::round>, "round"}},
		{"math.ceil", {Round<std::ceil>, "ceil"}},
		{"math.floor", {Round<std::floor>, "floor"}},
		{"math.abs", {Round<std::fabs>, "abs"}},
		{"math.sqrt", {Round<std::sqrt>, nullptr}},
		{"math.sin", {Trigonometry<std::sin>, nullptr}},
		{"math.cos", {Trigonometry<std::cos>, nullptr}},
		{"math.tan", {Trigonometry<std::tan>, nullptr}},
		{"math.min", {FindExtreme<false>, "min"}},
		{"math.max", {FindExtreme<true>, "max"}},
		{"math.clamp", {Clamp, "clamp"}},
		{"math.pow", {Power, nullptr}},
		{"math.random", {Random, "random"}},
		{"math.unit", {GetUnit, "unit"}},
		{"math.is-unitless", {IsUnitless, "unitless"}},

		{"color.lighten", {ShiftChannel<&ColourHSLA::lightness, 1>, "lighten"}},
		{"color.darken", {ShiftChannel<&ColourHSLA::lightness, -1>, "darken"}},
		{"color.saturate", {ShiftChannel<&ColourHSLA::saturation, 1>, "saturate"}},
		{"color.desaturate", {ShiftChannel<&ColourHSLA::saturation, -1>, "desaturate"}},
		{"color.opacify", {ShiftChannel<&ColourHSLA::alpha, 1>, "opacify"}},
		{"color.fade-in", {ShiftChannel<&ColourHSLA::alpha, 1>, "fade-in"}},
		{"color.transparentize", {ShiftChannel<&ColourHSLA::alpha, -1>, "transparentize"}},
		{"color.fade-out", {ShiftChannel<&ColourHSLA::alpha, -1>, "fade-out"}},
		{"color.adjust-hue", {AdjustHue, "adjust-hue"}},
		{"color.rgba", {SetAlpha, "rgba"}},
		{"color.rgb", {SetAlpha, "rgb"}},
		{"color.mix", {Mix, "mix"}},
		{"color.complement", {Complement, "complement"}},
		{"color.invert", {Invert, "invert"}},
		{"color.grayscale", {Grayscale, "grayscale"}},
		{"color.adjust", {ChangeColour<ColourChange::Adjust>, "adjust-color"}},
		{"color.scale", {ChangeColour<ColourChange::Scale>, "scale-color"}},
		{"color.change", {ChangeColour<ColourChange::Change>, "change-color"}},
		{"color.red", {GetChannel<&Colourb::red>, "red"}},
		{"color.green", {GetChannel<&Colourb::green>, "green"}},
		{"color.blue", {GetChannel<&Colourb::blue>, "blue"}},
		{"color.alpha", {GetAlpha, "alpha"}},
		{"color.opacity", {GetAlpha, "opacity"}},
		{"color.hue", {GetChannelHSL<&ColourHSLA::hue>, "hue"}},
		{"color.saturation", {GetChannelHSL<&ColourHSLA::saturation>, "saturation"}},
		{"color.lightness", {GetChannelHSL<&ColourHSLA::lightness>, "lightness"}},

		{"list.length", {GetLength, "length"}},
		{"list.nth", {GetNth, "nth"}},
		{"list.set-nth", {SetNth, "set-nth"}},
		{"list.append", {Append, "append"}},
		{"list.join", {Join, "join"}},
		{"list.index", {FindIndex, "index"}},
		{"list.zip", {Zip, "zip"}},
		{"list.separator", {GetSeparatorName, "list-separator"}},

		{"map.get", {GetFromMap, "map-get"}},
		{"map.has-key", {HasKey, "map-has-key"}},
		{"map.set", {SetInMap, nullptr}},
		{"map.merge", {MergeMaps, "map-merge"}},
		{"map.remove", {RemoveFromMap, "map-remove"}},
		{"map.keys", {GetEverySecond<0>, "map-keys"}},
		{"map.values", {GetEverySecond<1>, "map-values"}},

		{"string.quote", {Quote, "quote"}},
		{"string.unquote", {Unquote, "unquote"}},
		{"string.to-upper-case", {ChangeCase<StringUtilities::ToUpper>, "to-upper-case"}},
		{"string.to-lower-case", {ChangeCase<StringUtilities::ToLower>, "to-lower-case"}},
		{"string.length", {GetStringLength, "str-length"}},
		{"string.index", {FindInString, "str-index"}},
		{"string.slice", {Slice, "str-slice"}},
		{"string.insert", {InsertInString, "str-insert"}},
		{"string.unique-id", {MakeUniqueId, "unique-id"}},

		{"meta.type-of", {GetTypeName, "type-of"}},
		{"meta.inspect", {Inspect, "inspect"}},
		{"meta.if", {Choose, "if"}},
	};
	return functions;
}

static BuiltInFunction FindBuiltInFunction(const String& name)
{
	static const UnorderedMap<String, BuiltInFunction> global_functions = [] {
		UnorderedMap<String, BuiltInFunction> result;
		for (const auto& [full_name, entry] : GetBuiltInFunctions())
		{
			if (entry.global_name)
				result[entry.global_name] = entry.function;
		}
		return result;
	}();

	const auto it = GetBuiltInFunctions().find(name);
	if (it != GetBuiltInFunctions().end())
		return it->second.function;
	const auto it_global = global_functions.find(name);
	return it_global != global_functions.end() ? it_global->second : nullptr;
}

bool CallBuiltInFunction(Value& result, const String& name, const Arguments& arguments)
{
	const BuiltInFunction function = FindBuiltInFunction(name);
	return function && function(result, arguments);
}

bool IsFunctionWithoutCssEquivalent(const String& name)
{
	static const UnorderedSet<String> css_functions = {"rgb", "rgba", "min", "max", "clamp", "round", "abs", "saturate", "invert", "grayscale",
		"opacity", "alpha"};
	return css_functions.count(name) == 0 && FindBuiltInFunction(name) != nullptr;
}

} // namespace Rml::Scss
