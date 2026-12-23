#include "FilterColor.h"
#include "../../Include/RmlUi/Core/CompiledFilterShader.h"
#include "../../Include/RmlUi/Core/Element.h"
#include "../../Include/RmlUi/Core/PropertyDefinition.h"
#include "../../Include/RmlUi/Core/PropertyDictionary.h"
#include "../../Include/RmlUi/Core/RenderManager.h"

namespace Rml {

const char* const FilterBlend::Keywords = "normal=-1, multiply=0, screen, overlay, darken, lighten, color-dodge, color-burn, hard-light, soft-light, "
										  "difference, exclusion, plus-lighter, hue, saturation, color, luminosity";

CompiledFilter FilterTint::CompileFilter(Element* element) const
{
	return element->GetRenderManager()->CompileFilter("tint", Dictionary{{"color", Variant(color)}});
}

FilterTintInstancer::FilterTintInstancer()
{
	color_id = RegisterProperty("color", "white").AddParser("color").GetId();
	RegisterShorthand("filter", "color", ShorthandType::FallThrough);
}

SharedPtr<Filter> FilterTintInstancer::InstanceFilter(const String& /*name*/, const PropertyDictionary& properties)
{
	return MakeShared<FilterTint>(properties.GetProperty(color_id)->Get<Colourb>());
}

CompiledFilter FilterBlend::CompileFilter(Element* element) const
{
	return element->GetRenderManager()->CompileFilter("mix-blend", Dictionary{{"mode", Variant(mode)}});
}

} // namespace Rml
