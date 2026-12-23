#pragma once

#include "../../Include/RmlUi/Core/Types.h"

namespace Rml {

/// Splits a value by whitespace, except for any whitespace inside of parentheses, brackets, and quotes.
StringList SplitWords(const String& value);

/// Splits a value by commas, except for any commas inside of parentheses, brackets, and quotes.
StringList SplitCommas(const String& value);

/// Joins the items by the given text.
String JoinValues(const StringList& values, const char* separator);

} // namespace Rml
