#pragma once

#include "../../../Include/RmlUi/Core/Types.h"

namespace Rml::Scss {

struct Arguments;
struct Value;

/// Calls one of the functions included with the language, such as 'math.div', or by its global name if it has one, such as 'darken'.
/// @return False if there is no such function, or if the arguments make it an ordinary CSS function, such as in 'saturate(1.5)'.
bool CallBuiltInFunction(Value& result, const String& name, const Arguments& arguments);

/// Returns true for functions that only have a meaning in this language, and thus always need to be evaluated.
bool IsFunctionWithoutCssEquivalent(const String& name);

} // namespace Rml::Scss
