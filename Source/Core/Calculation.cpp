#include "Calculation.h"
#include "../../Include/RmlUi/Core/ComputedValues.h"
#include "../../Include/RmlUi/Core/Context.h"
#include "../../Include/RmlUi/Core/ElementDocument.h"
#include "../../Include/RmlUi/Core/Math.h"
#include "../../Include/RmlUi/Core/PropertyParser.h"
#include "../../Include/RmlUi/Core/StringUtilities.h"
#include "../../Include/RmlUi/Core/StyleSheetSpecification.h"
#include "ComputeProperty.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace Rml {

namespace {
	enum class Operation : uint8_t { Linear, Sum, Min, Max };

	struct Node {
		Operation operation = Operation::Linear;
		bool is_number = false;
		float percent = 0.f;
		float length = 0.f;
		float factor = 1.f;
		Vector<int> children;
	};

	using Calculation = Vector<Node>;

	class CalculationParser {
	public:
		CalculationParser(const String& text, const CalculationContext& context) : text(text), context(context) {}

		bool Parse()
		{
			root = ParseSum();
			SkipSpace();
			return !failed && position == text.size();
		}

		const Node& GetRoot() const { return nodes[root]; }
		bool UsesPercent() const { return uses_percent; }
		bool UsesLength() const { return uses_length; }

		Calculation TakeNodes()
		{
			std::swap(nodes[root], nodes.back());
			for (Node& node : nodes)
				for (int& child : node.children)
					child = (child == root ? (int)nodes.size() - 1 : child == (int)nodes.size() - 1 ? root : child);
			return std::move(nodes);
		}

	private:
		int Fail()
		{
			failed = true;
			return Add({});
		}
		int Add(Node node)
		{
			nodes.push_back(std::move(node));
			return (int)nodes.size() - 1;
		}

		void SkipSpace()
		{
			while (position < text.size() && StringUtilities::IsWhitespace(text[position]))
				position++;
		}
		bool Take(char character)
		{
			SkipSpace();
			if (position >= text.size() || text[position] != character)
				return false;
			position++;
			return true;
		}

		int Scale(int index, float factor)
		{
			Node node = nodes[index];
			if (node.operation == Operation::Linear)
			{
				node.percent *= factor;
				node.length *= factor;
			}
			else
			{
				node.factor *= factor;
			}
			return Add(std::move(node));
		}

		int Combine(Operation operation, const Vector<int>& children)
		{
			bool is_linear = true;
			bool has_percent = false;
			for (int child : children)
			{
				is_linear &= (nodes[child].operation == Operation::Linear);
				has_percent |= (nodes[child].percent != 0.f);
				if (nodes[child].is_number != nodes[children[0]].is_number)
					return Fail();
			}

			Node node;
			node.is_number = nodes[children[0]].is_number;
			if (is_linear && (operation == Operation::Sum || !has_percent))
			{
				node.length = (operation == Operation::Sum ? 0.f : nodes[children[0]].length);
				for (int child : children)
				{
					node.percent += nodes[child].percent;
					switch (operation)
					{
					case Operation::Min: node.length = Math::Min(node.length, nodes[child].length); break;
					case Operation::Max: node.length = Math::Max(node.length, nodes[child].length); break;
					default: node.length += nodes[child].length; break;
					}
				}
				return Add(std::move(node));
			}
			node.operation = operation;
			node.children = children;
			return Add(std::move(node));
		}

		int ParseSum()
		{
			Vector<int> terms = {ParseProduct()};
			while (!failed)
			{
				if (Take('+'))
					terms.push_back(ParseProduct());
				else if (Take('-'))
					terms.push_back(Scale(ParseProduct(), -1.f));
				else
					break;
			}
			return terms.size() == 1 ? terms[0] : Combine(Operation::Sum, terms);
		}

		int ParseProduct()
		{
			int left = ParseValue();
			while (!failed)
			{
				const bool multiplies = Take('*');
				if (!multiplies && !Take('/'))
					break;
				int right = ParseValue();
				if (multiplies && nodes[left].is_number && !nodes[right].is_number)
					std::swap(left, right);
				const Node& factor = nodes[right];
				if (!factor.is_number || factor.operation != Operation::Linear || (!multiplies && factor.length == 0.f))
					return Fail();
				left = Scale(left, multiplies ? factor.length : 1.f / factor.length);
			}
			return left;
		}

		int ParseValue()
		{
			if (Take('('))
			{
				const int inside = ParseSum();
				return Take(')') ? inside : Fail();
			}

			SkipSpace();
			const size_t start = position;
			while (position < text.size() && ((text[position] >= 'a' && text[position] <= 'z') || (text[position] >= 'A' && text[position] <= 'Z')))
				position++;
			if (position > start)
				return ParseFunction(StringUtilities::ToLower(text.substr(start, position - start)));
			return ParseNumber();
		}

		int ParseFunction(const String& name)
		{
			if (!Take('('))
				return Fail();
			Vector<int> arguments;
			do
				arguments.push_back(ParseSum());
			while (!failed && Take(','));
			if (failed || !Take(')'))
				return Fail();

			if (name == "calc" && arguments.size() == 1)
				return arguments[0];
			if (name == "min")
				return Combine(Operation::Min, arguments);
			if (name == "max")
				return Combine(Operation::Max, arguments);
			if (name == "clamp" && arguments.size() == 3)
				return Combine(Operation::Max, {arguments[0], Combine(Operation::Min, {arguments[1], arguments[2]})});
			return Fail();
		}

		int ParseNumber()
		{
			const char* begin = text.c_str() + position;
			char* end = nullptr;
			const float number = strtof(begin, &end);
			if (end == begin)
				return Fail();
			position += size_t(end - begin);

			const size_t start = position;
			while (position < text.size() && ((text[position] >= 'a' && text[position] <= 'z') || (text[position] >= 'A' && text[position] <= 'Z')))
				position++;
			const String unit_name = StringUtilities::ToLower(text.substr(start, position - start));

			Node node;
			if (unit_name.empty())
			{
				if (position < text.size() && text[position] == '%')
				{
					position++;
					uses_percent = true;
					node.percent = number;
				}
				else
				{
					node.is_number = true;
					node.length = number;
				}
				return Add(std::move(node));
			}

			static const UnorderedMap<String, Unit> units = {
				{"px", Unit::PX},
				{"dp", Unit::DP},
				{"vw", Unit::VW},
				{"vh", Unit::VH},
				{"em", Unit::EM},
				{"rem", Unit::REM},
				{"in", Unit::INCH},
				{"cm", Unit::CM},
				{"mm", Unit::MM},
				{"pt", Unit::PT},
				{"pc", Unit::PC},
			};
			const auto it = units.find(unit_name);
			if (it == units.end())
				return Fail();
			uses_length = true;
			node.length = ComputeLength(NumericValue(number, it->second), context.font_size, context.document_font_size, context.dp_ratio,
				context.vp_dimensions);
			return Add(std::move(node));
		}

		const String& text;
		const CalculationContext& context;
		size_t position = 0;
		Calculation nodes;
		int root = 0;
		bool failed = false;
		bool uses_percent = false;
		bool uses_length = false;
	};

	constexpr uint32_t NAME_BITS = 0x7fc00000u;
	constexpr uint32_t MAX_CALCULATIONS = 0x003fffffu;

	Vector<Calculation>& GetCalculations()
	{
		static Vector<Calculation> calculations;
		return calculations;
	}

	float NameCalculation(const String& text, const CalculationContext& context, Calculation calculation)
	{
		static UnorderedMap<String, uint32_t> names;
		auto& calculations = GetCalculations();
		const String key = text + String(reinterpret_cast<const char*>(&context), sizeof(context));
		auto it = names.find(key);
		if (it == names.end())
		{
			it = names.emplace(key, (uint32_t)Math::Min(calculations.size(), size_t(MAX_CALCULATIONS))).first;
			calculations.push_back(std::move(calculation));
		}
		const uint32_t bits = NAME_BITS | it->second;
		float name;
		memcpy(&name, &bits, sizeof(name));
		return name;
	}

	float Evaluate(const Calculation& calculation, const Node& node, float base_value)
	{
		if (node.operation == Operation::Linear)
			return node.length + node.percent * 0.01f * base_value;
		float result = Evaluate(calculation, calculation[node.children[0]], base_value);
		for (size_t i = 1; i < node.children.size(); i++)
		{
			const float value = Evaluate(calculation, calculation[node.children[i]], base_value);
			switch (node.operation)
			{
			case Operation::Min: result = Math::Min(result, value); break;
			case Operation::Max: result = Math::Max(result, value); break;
			default: result += value; break;
			}
		}
		return result * node.factor;
	}
} // namespace

bool ParseCalculation(Property& property, const String& value, Units units)
{
	const CalculationContext context;
	CalculationParser parser(value, context);
	if (!parser.Parse())
		return false;

	const Node& root = parser.GetRoot();
	if (root.is_number && root.operation == Operation::Linear)
	{
		property.value = root.length;
		property.unit = Unit::NUMBER;
		return Any(units & Unit::NUMBER);
	}
	if (parser.UsesPercent() && !Any(units & Unit::PERCENT))
		return false;
	if (parser.UsesLength() && !Any(units & Unit::LENGTH))
		return false;
	property.value = value;
	property.unit = Unit::CALCULATION;
	return true;
}

Property ResolveCalculation(const Property& property, const CalculationContext& context)
{
	const String text = property.Get<String>();
	CalculationParser parser(text, context);
	if (!parser.Parse())
		return Property(0.f, Unit::PX);
	const Node& root = parser.GetRoot();
	if (root.operation == Operation::Linear && root.percent == 0.f)
		return Property(root.length, Unit::PX);
	return Property(NameCalculation(text, context, parser.TakeNodes()), Unit::PERCENT);
}

float EvaluateCalculation(float name, float base_value)
{
	uint32_t bits;
	memcpy(&bits, &name, sizeof(bits));
	const auto& calculations = GetCalculations();
	const size_t index = bits & MAX_CALCULATIONS;
	if (index >= calculations.size())
		return 0.f;
	const Calculation& calculation = calculations[index];
	return Evaluate(calculation, calculation.back(), base_value);
}

float ResolveLengthPercentage(const Property& property, Element* element, float base_value)
{
	if (property.unit != Unit::CALCULATION)
		return element->ResolveNumericValue(property.GetNumericValue(), base_value);

	CalculationContext context;
	context.font_size = element->GetComputedValues().font_size();
	if (ElementDocument* document = element->GetOwnerDocument())
		context.document_font_size = document->GetComputedValues().font_size();
	if (Context* element_context = element->GetContext())
	{
		context.dp_ratio = element_context->GetDensityIndependentPixelRatio();
		context.vp_dimensions = Vector2f(element_context->GetDimensions());
	}
	const Property resolved = ResolveCalculation(property, context);
	return resolved.unit == Unit::PERCENT ? EvaluateCalculation(resolved.Get<float>(), base_value) : resolved.Get<float>();
}

bool ResolveLengthPercentage(float& result, const String& value, Element* element, float base_value)
{
	Property property;
	if (!StyleSheetSpecification::GetParser("length_percent")->ParseValue(property, value, {}))
		return false;
	result = ResolveLengthPercentage(property, element, base_value);
	return true;
}

} // namespace Rml
