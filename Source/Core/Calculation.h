#pragma once

#include "../../Include/RmlUi/Core/Property.h"
#include "../../Include/RmlUi/Core/Types.h"

namespace Rml {

class Element;

struct CalculationContext {
	float font_size = 16.f;
	float document_font_size = 16.f;
	float dp_ratio = 1.f;
	Vector2f vp_dimensions = Vector2f(1000.f);
};

/// Reads calc(), min(), max() and clamp(). Plain numbers are resolved at once, anything else waits for its element.
bool ParseCalculation(Property& property, const String& value, Units units);

/// Gives a pixel length, or a percentage whose value names a calculation that needs the size of the container.
Property ResolveCalculation(const Property& property, const CalculationContext& context);

inline bool NamesCalculation(float value)
{
	return value != value;
}

float EvaluateCalculation(float name, float base_value);

/// Resolves a parsed length, percentage, or calculation to pixels.
float ResolveLengthPercentage(const Property& property, Element* element, float base_value);
/// Parses and resolves a length, percentage, or calculation to pixels. Returns false if the value is not valid.
bool ResolveLengthPercentage(float& result, const String& value, Element* element, float base_value);

} // namespace Rml
