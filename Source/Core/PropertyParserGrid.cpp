#include "PropertyParserGrid.h"
#include "Layout/GridTemplate.h"

namespace Rml {

PropertyParserGrid::PropertyParserGrid(Type type) : type(type) {}

bool PropertyParserGrid::ParseValue(Property& property, const String& value, const ParameterMap& /*parameters*/) const
{
	GridTrackList tracks;
	GridAreas areas;
	GridLine line;

	bool is_valid = false;
	switch (type)
	{
	case Type::Tracks: is_valid = ParseGridTrackList(tracks, value); break;
	case Type::Areas: is_valid = ParseGridAreas(areas, value); break;
	case Type::Line: is_valid = ParseGridLine(line, value); break;
	}
	if (!is_valid)
		return false;

	property.value = value;
	property.unit = Unit::STRING;
	return true;
}

} // namespace Rml
