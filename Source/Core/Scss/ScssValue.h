#pragma once

#include "../../../Include/RmlUi/Core/Types.h"

namespace Rml::Scss {

/**
    A value in a style sheet, such as '12px', 'bold', '"text"', '1px solid red', or '(small: 8px, large: 16px)'.
 */
struct Value {
	enum class Type : uint8_t { Null, Boolean, Number, Word, Quoted, List, Map };

	Type type = Type::Null;
	double number = 0.0;
	String text;              // The unit of numbers.
	Vector<Value> items;      // Maps store their keys and values in turns.
	char separator = ' ';
	bool is_computed = false; // Any result of a variable, function, or parentheses, which can be divided using '/'.

	static Value MakeBoolean(bool value);
	static Value MakeNumber(double number, String unit = {});
	static Value MakeWord(String text);
	static Value MakeQuoted(String text);
	static Value MakeList(Vector<Value> items, char separator);
	static Value MakeMap(Vector<Value> keys_and_values);

	bool Is(Type other) const { return type == other; }
	bool IsTrue() const { return type == Type::Boolean ? number != 0.0 : type != Type::Null; }
	bool IsText() const { return type == Type::Word || type == Type::Quoted; }

	/// Returns the items of a list, where a map acts as a list of pairs, and any other value as a list with a single item.
	Vector<Value> GetElements() const;

	const Value* Find(const Value& key) const;
	void Set(const Value& key, Value value);

	/// Returns the value as written in a declaration.
	String ToCss() const;
	/// Returns the value without any quotes, such as in '#{$name}'.
	String ToPlain() const;
};
bool operator==(const Value& a, const Value& b);

} // namespace Rml::Scss
