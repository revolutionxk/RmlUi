#pragma once

#include "../../../Include/RmlUi/Core/Types.h"
#include "ScssValue.h"

namespace Rml::Scss {

struct Arguments {
	Vector<Value> values;
	UnorderedMap<String, Value> named;

	/// Returns the argument with the given position or name, or nullptr if it is not given.
	const Value* Get(size_t index, const char* name) const;
};

/**
    Provides the variables and functions available to an expression.
 */
class ExpressionInterface {
public:
	virtual const Value* FindVariable(const String& name) = 0;
	virtual bool HasFunction(const String& name) = 0;
	/// Returns false if there is no such function.
	virtual bool CallFunction(Value& result, const String& name, const Arguments& arguments) = 0;

protected:
	~ExpressionInterface() = default;
};

/**
    Evaluates an expression using recursive descent, from the operators with the lowest precedence to the highest.
 */
class Expression {
public:
	Expression(const String& text, ExpressionInterface& names) : text(text), names(names) {}

	/// Returns true for ordinary CSS values, which do not need to be evaluated.
	static bool IsPlainValue(const String& text, ExpressionInterface& names);

	Value Evaluate();
	Arguments EvaluateArguments();

private:
	Value ParseCommaList();
	Value ParseSpaceList();
	Value ParseOr();
	Value ParseAnd();
	Value ParseComparison();
	Value ParseSum();
	Value ParseProduct();
	Value ParseSigned();
	Value ParseTerm();
	Value ParseNumber();
	Value ParseString();
	Value ParseParentheses();
	Value ParseVariable(const String& name);
	Value ParseFunction(const String& name);
	String ParseRawArguments();
	String ParseName();

	char Peek(size_t offset = 0) const { return index + offset < text.size() ? text[index + offset] : '\0'; }
	bool IsAtEndOfList() const;
	bool SkipWhitespace();
	bool Take(char character);
	bool TakeWord(const char* word);

	const String& text;
	ExpressionInterface& names;
	size_t index = 0;
	bool allow_division = false;
};

} // namespace Rml::Scss
