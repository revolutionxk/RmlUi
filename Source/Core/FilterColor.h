#pragma once

#include "../../Include/RmlUi/Core/Filter.h"
#include "../../Include/RmlUi/Core/ID.h"
#include "../../Include/RmlUi/Core/Types.h"

namespace Rml {

/**
    Multiplies the element by a color.
 */
class FilterTint : public Filter {
public:
	FilterTint(Colourb color) : color(color) {}

	CompiledFilter CompileFilter(Element* element) const override;

private:
	Colourb color;
};

class FilterTintInstancer : public FilterInstancer {
public:
	FilterTintInstancer();

	SharedPtr<Filter> InstanceFilter(const String& name, const PropertyDictionary& properties) override;

private:
	PropertyId color_id;
};

/**
    Blends the element with the layer below it, using one of the modes of the 'mix-blend-mode' property.
 */
class FilterBlend : public Filter {
public:
	static constexpr int Normal = -1;
	static const char* const Keywords;

	FilterBlend(int mode) : mode(mode) {}

	CompiledFilter CompileFilter(Element* element) const override;

private:
	int mode;
};

} // namespace Rml
