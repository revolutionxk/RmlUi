#pragma once

#include "../../Include/RmlUi/Core/Types.h"

namespace Rml {

using DeclarationList = Vector<Pair<String, String>>;

/// Rewrites a declaration written in standard CSS to the equivalent RCSS declarations, such as 'background: url(image.png) center / cover'. This
/// includes properties and keywords which are known by other names here. Any other declarations are kept as they are.
DeclarationList ExpandStandardDeclaration(const String& name, const String& value);

} // namespace Rml
