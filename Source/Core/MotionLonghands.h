#pragma once

#include "../../Include/RmlUi/Core/Animation.h"
#include "../../Include/RmlUi/Core/ID.h"
#include "../../Include/RmlUi/Core/PropertyIdSet.h"
#include "../../Include/RmlUi/Core/Types.h"

namespace Rml {

/// Gives the value of a longhand, or an empty string when it is not declared.
using GetLonghand = Function<String(PropertyId)>;

/// Apply longhands such as animation-delay over the values of the shorthand. Returns false when there are none.
bool ApplyAnimationLonghands(AnimationList& list, const GetLonghand& get_longhand);
bool ApplyTransitionLonghands(TransitionList& list, const GetLonghand& get_longhand);

bool HasAnimationLonghand(const PropertyIdSet& properties);
bool HasTransitionLonghand(const PropertyIdSet& properties);

} // namespace Rml
