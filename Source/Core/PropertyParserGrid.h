#pragma once

#include "../../Include/RmlUi/Core/PropertyParser.h"

namespace Rml {

/**
    Validates the values used for placing and sizing the tracks of a grid. The value is stored as written, and resolved during layout.
 */
class PropertyParserGrid : public PropertyParser {
public:
	enum class Type { Tracks, Areas, Line };

	explicit PropertyParserGrid(Type type);

	/// Called to parse a RCSS string declaration.
	/// @param[out] property The property to set the parsed value on.
	/// @param[in] value The raw value defined for this property.
	/// @param[in] parameters The parameters defined for this property; not used for this parser.
	/// @return True if the value was validated successfully, false otherwise.
	bool ParseValue(Property& property, const String& value, const ParameterMap& parameters) const override;

private:
	const Type type;
};

} // namespace Rml
