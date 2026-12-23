#pragma once

#include "../../Include/RmlUi/Core/Types.h"

namespace Rml {

class Context;
class Element;

/**
    Handles the pseudo-classes for elements that are entering and leaving.

    The ':intro' pseudo-class is set on new elements during their first update. Together with a transition this lets an element move from its intro
    style to its normal style. Likewise, ':outro' is set on elements to be removed, which stay around until their transitions and animations are done.
 */
class ElementPresence {
public:
	static void Initialise();
	static void Shutdown();

	/// Called when any of the pseudo-classes are found in a style sheet. They are not set on any elements until then.
	static void EnablePseudoClass(const String& name);

	static void OnElementCreate(Element* element);
	static void OnElementDestroy(Element* element);

	static void BeforeUpdate(Context* context);
	static void AfterUpdate(Context* context);

	/// Removes the element, either now or once its outro is done.
	static void Remove(Element* element);
};

} // namespace Rml
